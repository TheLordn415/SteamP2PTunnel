#include "steam_tunnel/udp_forwarder.hpp"

#include <asio/bind_executor.hpp>
#include <asio/buffer.hpp>
#include <asio/error.hpp>
#include <asio/ip/address.hpp>
#include <asio/post.hpp>

#include <system_error>
#include <utility>

namespace steam_tunnel {
namespace {

constexpr std::size_t max_pending_writes = 8U;

std::string socket_error(const std::string& context, const std::error_code& error) {
    return context + " (error " + std::to_string(error.value()) + ": " + error.message() + ')';
}

} // namespace

UdpForwarder::UdpForwarder(asio::io_context& io_context)
    : strand_{asio::make_strand(io_context)}, resolver_{strand_}, socket_{strand_} {}

UdpForwarder::~UdpForwarder() {
    std::error_code ignored;
    resolver_.cancel();
    socket_.close(ignored);
}

std::uint16_t UdpForwarder::start_client(const std::string& bind_host, const std::uint16_t port,
                                         const std::chrono::seconds endpoint_idle_timeout,
                                         DatagramHandler handler, ErrorHandler error_handler,
                                         DropHandler drop_handler) {
    if (role_ != Role::none || port == 0U || endpoint_idle_timeout <= std::chrono::seconds::zero() ||
        !handler) {
        throw UdpForwarderError("Client UDP listener options are invalid");
    }
    std::error_code error;
    const asio::ip::address address = asio::ip::make_address(bind_host, error);
    if (error || !address.is_v4() || address.to_v4() != asio::ip::address_v4::loopback()) {
        throw UdpForwarderError("Client UDP listener must bind to 127.0.0.1");
    }

    socket_.open(asio::ip::udp::v4(), error);
    if (!error) {
        socket_.set_option(asio::socket_base::reuse_address(false), error);
    }
    if (!error) {
        socket_.bind(asio::ip::udp::endpoint{address, port}, error);
    }
    if (error) {
        std::error_code ignored;
        socket_.close(ignored);
        throw UdpForwarderError(socket_error("Cannot bind the requested UDP port", error));
    }

    role_ = Role::client;
    endpoint_idle_timeout_ = endpoint_idle_timeout;
    datagram_handler_ = std::move(handler);
    error_handler_ = std::move(error_handler);
    drop_handler_ = std::move(drop_handler);
    selected_port_ = port;
    running_ = true;
    begin_receive();
    return port;
}

void UdpForwarder::start_host(std::string target_host, const std::uint16_t target_port,
                              DatagramHandler handler, ReadyHandler ready_handler,
                              ErrorHandler error_handler, DropHandler drop_handler) {
    if (role_ != Role::none || target_host.empty() || target_port == 0U || !handler ||
        !ready_handler) {
        throw UdpForwarderError("Host UDP target options are invalid");
    }
    role_ = Role::host;
    target_host_ = std::move(target_host);
    target_port_ = target_port;
    datagram_handler_ = std::move(handler);
    ready_handler_ = std::move(ready_handler);
    error_handler_ = std::move(error_handler);
    drop_handler_ = std::move(drop_handler);
    begin_host_resolve(true);
}

std::optional<UdpDropReason> UdpForwarder::try_send(const std::span<const std::byte> datagram,
                                                    WriteTimingHandler timing) {
    if (datagram.size() > TunnelProtocol::max_udp_datagram_payload_size) {
        dropped_datagrams_.fetch_add(1U, std::memory_order_relaxed);
        return UdpDropReason::invalid_size;
    }
    const auto endpoint_generation = client_endpoint_generation_.load();
    if (stopped_ || role_ == Role::none ||
        (role_ == Role::client && (!running_ || endpoint_generation == 0))) {
        dropped_datagrams_.fetch_add(1U, std::memory_order_relaxed);
        return UdpDropReason::local_unavailable;
    }
    auto used = write_slots_used_.load(std::memory_order_relaxed);
    // Reserve before posting so the executor's own queue also stays bounded.
    do {
        if (used >= max_pending_writes) {
            dropped_datagrams_.fetch_add(1U, std::memory_order_relaxed);
            return UdpDropReason::local_queue_full;
        }
    } while (!write_slots_used_.compare_exchange_weak(used, used + 1U, std::memory_order_relaxed));

    try {
        auto write =
            std::make_shared<PendingWrite>(std::vector<std::byte>{datagram.begin(), datagram.end()},
                                           std::move(timing), used + 1U, endpoint_generation);
        const auto self = shared_from_this();
        asio::post(strand_, [self, write = std::move(write)] {
            if (self->stopped_) {
                self->write_slots_used_.fetch_sub(1U, std::memory_order_relaxed);
                return;
            }
            self->pending_writes_.push_back(write);
            self->begin_send();
        });
    } catch (...) {
        write_slots_used_.fetch_sub(1U, std::memory_order_relaxed);
        throw;
    }
    return std::nullopt;
}

void UdpForwarder::stop() noexcept {
    stopped_ = true;
    running_ = false;
    const std::weak_ptr<UdpForwarder> weak = weak_from_this();
    asio::post(strand_, [weak] {
        if (const std::shared_ptr<UdpForwarder> self = weak.lock()) {
            std::error_code ignored;
            self->resolver_.cancel();
            self->socket_.cancel(ignored);
            self->socket_.close(ignored);
            self->discard_pending_writes(std::nullopt);
            self->selected_port_ = 0U;
        }
    });
}

bool UdpForwarder::running() const noexcept { return running_; }

std::uint16_t UdpForwarder::port() const noexcept { return selected_port_; }

UdpForwarderStatistics UdpForwarder::statistics() const noexcept {
    return {
        .received_datagrams = received_datagrams_,
        .received_bytes = received_bytes_,
        .sent_datagrams = sent_datagrams_,
        .sent_bytes = sent_bytes_,
        .dropped_datagrams = dropped_datagrams_,
    };
}

void UdpForwarder::begin_receive() {
    if (!running_ || stopped_) {
        return;
    }
    const std::shared_ptr<UdpForwarder> self = shared_from_this();
    const auto handler = [self](const std::error_code& error, const std::size_t transferred) {
        if (self->stopped_)
            return;
        if (error) {
            if (error != asio::error::operation_aborted) {
                self->handle_socket_failure("UDP receive failed", error);
            }
            return;
        }

        bool accepted = true;
        if (self->role_ == Role::client) {
            const auto now = std::chrono::steady_clock::now();
            if (self->client_endpoint_generation_ == 0 ||
                now - self->client_last_activity_ >= self->endpoint_idle_timeout_) {
                if (self->receive_endpoint_ != self->client_endpoint_) {
                    self->client_endpoint_ = self->receive_endpoint_;
                    ++self->client_endpoint_generation_;
                }
            } else if (self->receive_endpoint_ != self->client_endpoint_) {
                accepted = false;
                self->record_async_drop(UdpDropReason::local_foreign_endpoint);
            }
            if (accepted) {
                self->client_last_activity_ = now;
            }
        }

        if (accepted) {
            self->received_datagrams_.fetch_add(1U, std::memory_order_relaxed);
            self->received_bytes_.fetch_add(transferred, std::memory_order_relaxed);
            if (self->datagram_handler_) {
                self->datagram_handler_(
                    std::span<const std::byte>{self->receive_buffer_.data(), transferred});
            }
        }
        self->begin_receive();
    };

    if (role_ == Role::client) {
        socket_.async_receive_from(asio::buffer(receive_buffer_), receive_endpoint_,
                                   asio::bind_executor(strand_, handler));
    } else {
        socket_.async_receive(asio::buffer(receive_buffer_), asio::bind_executor(strand_, handler));
    }
}

void UdpForwarder::begin_host_resolve(const bool initial_attempt) {
    if (stopped_ || role_ != Role::host || resolving_) {
        return;
    }
    resolving_ = true;
    const std::shared_ptr<UdpForwarder> self = shared_from_this();
    resolver_.async_resolve(
        asio::ip::udp::v4(), target_host_, std::to_string(target_port_),
        asio::bind_executor(
            strand_, [self, initial_attempt](const std::error_code& resolve_error,
                                             asio::ip::udp::resolver::results_type results) {
                self->resolving_ = false;
                if (self->stopped_)
                    return;
                std::error_code error = resolve_error;
                if (!error && results.empty()) {
                    error = asio::error::host_not_found;
                }
                if (!error) {
                    std::error_code ignored;
                    self->socket_.close(ignored);
                    self->socket_.open(results.begin()->endpoint().protocol(), error);
                    if (!error) {
                        self->socket_.connect(results.begin()->endpoint(), error);
                    }
                }
                if (error) {
                    self->running_ = false;
                    self->discard_pending_writes(UdpDropReason::local_socket_error);
                    if (initial_attempt && self->ready_handler_) {
                        std::exchange(self->ready_handler_, {})(error);
                    } else if (self->error_handler_) {
                        self->error_handler_(socket_error("Cannot prepare the UDP target", error));
                    }
                    return;
                }

                self->running_ = true;
                self->begin_receive();
                if (initial_attempt && self->ready_handler_) {
                    std::exchange(self->ready_handler_, {})(std::error_code{});
                }
                self->begin_send();
            }));
}

void UdpForwarder::begin_send() {
    if (stopped_ || write_in_progress_ || pending_writes_.empty())
        return;
    if (role_ == Role::host && !running_) {
        begin_host_resolve(false);
        return;
    }
    if (!running_) {
        discard_pending_writes(UdpDropReason::local_unavailable);
        return;
    }

    while (role_ == Role::client && !pending_writes_.empty() &&
           pending_writes_.front()->endpoint_generation != client_endpoint_generation_) {
        pending_writes_.pop_front();
        write_slots_used_.fetch_sub(1U, std::memory_order_relaxed);
        record_async_drop(UdpDropReason::local_unavailable);
    }
    if (pending_writes_.empty())
        return;
    auto write = std::move(pending_writes_.front());
    pending_writes_.pop_front();
    write_in_progress_ = true;
    const auto started =
        write->timing ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const std::shared_ptr<UdpForwarder> self = shared_from_this();
    const auto completion = [self, write, started](const std::error_code& error,
                                                   const std::size_t transferred) {
        self->write_in_progress_ = false;
        self->write_slots_used_.fetch_sub(1U, std::memory_order_relaxed);
        if (self->stopped_)
            return;
        if (error) {
            self->record_async_drop(UdpDropReason::local_socket_error);
            if (error != asio::error::operation_aborted) {
                if (self->running_)
                    self->handle_socket_failure("UDP send failed", error);
            }
        } else {
            self->sent_datagrams_.fetch_add(1U, std::memory_order_relaxed);
            self->sent_bytes_.fetch_add(transferred, std::memory_order_relaxed);
            if (write->timing)
                write->timing(started, std::chrono::steady_clock::now(), write->outstanding);
        }
        self->begin_send();
    };
    if (role_ == Role::client) {
        socket_.async_send_to(asio::buffer(write->datagram), client_endpoint_,
                              asio::bind_executor(strand_, completion));
    } else {
        socket_.async_send(asio::buffer(write->datagram), asio::bind_executor(strand_, completion));
    }
}

void UdpForwarder::discard_pending_writes(const std::optional<UdpDropReason> reason) {
    const auto count = pending_writes_.size();
    pending_writes_.clear();
    write_slots_used_.fetch_sub(count, std::memory_order_relaxed);
    if (reason)
        for (std::size_t index = 0; index < count; ++index)
            record_async_drop(*reason);
}

void UdpForwarder::handle_socket_failure(const std::string& context,
                                         const std::error_code& error) {
    running_ = false;
    std::error_code ignored;
    socket_.close(ignored);
    if (error_handler_) {
        error_handler_(socket_error(context, error));
    }
    if (!write_in_progress_ && !pending_writes_.empty())
        begin_send();
}

void UdpForwarder::record_async_drop(const UdpDropReason reason) {
    dropped_datagrams_.fetch_add(1U, std::memory_order_relaxed);
    if (drop_handler_) {
        drop_handler_(reason);
    }
}

} // namespace steam_tunnel
