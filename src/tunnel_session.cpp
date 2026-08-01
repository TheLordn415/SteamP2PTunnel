#include "steam_tunnel/tunnel_session.hpp"

#include <asio/bind_executor.hpp>
#include <asio/buffer.hpp>
#include <asio/error.hpp>
#include <asio/post.hpp>
#include <asio/write.hpp>

#include <algorithm>
#include <chrono>
#include <exception>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace steam_tunnel {
namespace {

constexpr std::uint8_t minecraft_java_tunnel_type = 1;
constexpr std::uint16_t handshake_rejected = 1;
constexpr std::uint16_t backend_unavailable = 2;
constexpr std::uint16_t close_normal = 0;
constexpr std::uint16_t close_io_error = 1;
constexpr std::uint16_t close_queue_overflow = 2;
constexpr std::uint16_t protocol_error = 1;
constexpr int transport_close_reason = 1000;
constexpr auto heartbeat_interval = std::chrono::seconds{15};
constexpr auto health_check_interval = std::chrono::seconds{1};
constexpr auto aggregation_delay = std::chrono::milliseconds{2};
constexpr auto backpressure_poll_interval = std::chrono::milliseconds{10};

std::string portable_error_message(const std::string_view context, const std::error_code& error) {
    return std::string{context} + " (error " + std::to_string(error.value()) + ')';
}

} // namespace

TunnelSession::TunnelSession(asio::io_context& io_context, TunnelSessionOptions options,
                             SendHandler send_handler, PendingBytesHandler pending_bytes_handler,
                             CloseTransportHandler close_transport_handler,
                             StateHandler state_handler)
    : io_context_{io_context}, strand_{asio::make_strand(io_context)}, options_{std::move(options)},
      send_handler_{std::move(send_handler)},
      pending_bytes_handler_{std::move(pending_bytes_handler)},
      close_transport_handler_{std::move(close_transport_handler)},
      state_handler_{std::move(state_handler)}, handshake_timer_{strand_}, health_timer_{strand_},
      aggregation_timer_{strand_}, backpressure_timer_{strand_},
      last_incoming_activity_{std::chrono::steady_clock::now()},
      last_ping_sent_{last_incoming_activity_} {
    if (options_.remote_steam_id == 0U || !send_handler_ || !pending_bytes_handler_ ||
        !close_transport_handler_) {
        throw std::invalid_argument("TunnelSession requires valid peer and transport callbacks");
    }
    if (options_.minecraft_host.empty() || options_.minecraft_port == 0U ||
        options_.handshake_timeout <= std::chrono::seconds::zero() ||
        options_.idle_timeout < options_.handshake_timeout ||
        options_.queue_limit_bytes < TunnelProtocol::max_data_payload_size) {
        throw std::invalid_argument("TunnelSession options are invalid");
    }
    aggregate_buffer_.reserve(TunnelProtocol::max_data_payload_size);
}

void TunnelSession::start() {
    if (started_.exchange(true)) {
        throw std::logic_error("TunnelSession is already started");
    }
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    asio::post(strand_, [self] { self->start_health_check(); });
}

bool TunnelSession::try_attach_client_socket(asio::ip::tcp::socket socket) {
    if (options_.role != SessionRole::client) {
        return false;
    }
    SessionState expected = SessionState::waiting;
    if (!state_.compare_exchange_strong(expected, SessionState::handshaking)) {
        return false;
    }

    const std::shared_ptr<TunnelSession> self = shared_from_this();
    asio::post(strand_, [self, socket = std::move(socket)]() mutable {
        if (self->state_ != SessionState::handshaking) {
            std::error_code ignored;
            socket.close(ignored);
            return;
        }
        self->tcp_socket_.emplace(std::move(socket));
        self->update_state(SessionState::handshaking, "Local Minecraft client connected");
        const HandshakeRequest request{
            .application_version = self->options_.application_version,
            .tunnel_type = minecraft_java_tunnel_type,
            .session_nonce = self->options_.session_nonce,
        };
        if (self->send_frame(TunnelProtocol::make_handshake_request(request))) {
            self->start_handshake_timeout();
        }
    });
    return true;
}

void TunnelSession::receive_wire_message(const std::span<const std::byte> wire_message) {
    std::vector<std::byte> owned{wire_message.begin(), wire_message.end()};
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    asio::post(strand_, [self, wire_message = std::move(owned)]() mutable {
        self->handle_wire_message(std::move(wire_message));
    });
}

void TunnelSession::transport_disconnected(std::string reason) {
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    asio::post(strand_, [self, reason = std::move(reason)] {
        self->terminate(reason.empty() ? "Steam transport disconnected" : reason, false);
    });
}

void TunnelSession::stop() {
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    asio::post(strand_, [self] { self->terminate("Application shutdown", false); });
}

SessionState TunnelSession::state() const noexcept { return state_; }

std::uint64_t TunnelSession::remote_steam_id() const noexcept { return options_.remote_steam_id; }

TunnelSessionStatistics TunnelSession::statistics() const noexcept {
    return {
        .tcp_to_steam_bytes = tcp_to_steam_bytes_,
        .steam_to_tcp_bytes = steam_to_tcp_bytes_,
    };
}

void TunnelSession::handle_wire_message(std::vector<std::byte> wire_message) {
    if (state_ == SessionState::stopped) {
        return;
    }
    try {
        Frame frame = TunnelProtocol::deserialize(wire_message);
        last_incoming_activity_ = std::chrono::steady_clock::now();
        handle_frame(std::move(frame));
    } catch (const ProtocolError& error) {
        protocol_violation(error.what());
    }
}

void TunnelSession::handle_frame(Frame frame) {
    switch (frame.type) {
    case FrameType::handshake_request:
        handle_handshake_request(frame);
        break;
    case FrameType::handshake_response:
        handle_handshake_response(frame);
        break;
    case FrameType::data:
        handle_data(std::move(frame));
        break;
    case FrameType::close:
        handle_close(frame);
        break;
    case FrameType::ping: {
        const std::uint64_t token = TunnelProtocol::parse_heartbeat(frame);
        static_cast<void>(send_frame(TunnelProtocol::make_heartbeat(FrameType::pong, token)));
        break;
    }
    case FrameType::pong:
        static_cast<void>(TunnelProtocol::parse_heartbeat(frame));
        break;
    case FrameType::error:
        handle_error(frame);
        break;
    default:
        protocol_violation("Unsupported frame type");
        break;
    }
}

void TunnelSession::handle_handshake_request(const Frame& frame) {
    if (options_.role != SessionRole::host || state_ != SessionState::waiting) {
        protocol_violation("Unexpected handshake request");
        return;
    }

    const HandshakeRequest request = TunnelProtocol::parse_handshake_request(frame);
    if (request.application_version != options_.application_version ||
        request.tunnel_type != minecraft_java_tunnel_type ||
        request.session_nonce != options_.session_nonce) {
        static_cast<void>(send_frame(TunnelProtocol::make_handshake_response(
            0U, HandshakeResponse{.result_code = handshake_rejected,
                                  .message = "Handshake identity or version mismatch"})));
        terminate("Rejected incompatible or unauthorized handshake", true);
        return;
    }

    update_state(SessionState::handshaking, "Opening Minecraft Server connection");
    begin_host_backend_connect();
}

void TunnelSession::handle_handshake_response(const Frame& frame) {
    if (options_.role != SessionRole::client || state_ != SessionState::handshaking) {
        protocol_violation("Unexpected handshake response");
        return;
    }

    const HandshakeResponse response = TunnelProtocol::parse_handshake_response(frame);
    std::error_code ignored;
    handshake_timer_.cancel(ignored);
    if (response.result_code != 0U) {
        close_stream(response.result_code,
                     response.message.empty() ? "Host rejected the tunnel" : response.message,
                     false);
        return;
    }

    stream_id_ = frame.stream_id;
    update_state(SessionState::active, "Tunnel handshake completed");
    begin_tcp_read();
}

void TunnelSession::handle_data(Frame frame) {
    if (state_ != SessionState::active || frame.stream_id != stream_id_) {
        protocol_violation("Data frame references an inactive stream");
        return;
    }
    enqueue_tcp_write(std::move(frame.payload));
}

void TunnelSession::handle_close(const Frame& frame) {
    const CloseMessage close = TunnelProtocol::parse_close(frame);
    if (state_ != SessionState::active || frame.stream_id != stream_id_) {
        protocol_violation("Close frame references an inactive stream");
        return;
    }
    close_stream(close.code, close.message.empty() ? "Remote stream closed" : close.message, false);
}

void TunnelSession::handle_error(const Frame& frame) {
    const ErrorMessage error = TunnelProtocol::parse_error(frame);
    const std::string reason = error.message.empty() ? "Remote protocol error" : error.message;
    if (frame.stream_id == 0U) {
        terminate(reason, true);
        return;
    }
    if (state_ == SessionState::active && frame.stream_id == stream_id_) {
        close_stream(error.code, reason, false);
        return;
    }
    protocol_violation("Error frame references an inactive stream");
}

void TunnelSession::begin_host_backend_connect() {
    connector_ = std::make_shared<TcpConnector>(io_context_);
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    connector_->connect(
        options_.minecraft_host, options_.minecraft_port, options_.handshake_timeout,
        [self](TcpConnectResult result) mutable {
            asio::post(self->strand_, [self, result = std::move(result)]() mutable {
                if (self->state_ != SessionState::handshaking) {
                    return;
                }
                self->connector_.reset();
                std::error_code ignored;
                self->handshake_timer_.cancel(ignored);
                if (result.error || !result.socket) {
                    const std::string message =
                        result.error
                            ? portable_error_message("Minecraft Server unavailable", result.error)
                            : "Minecraft Server connection returned no socket";
                    static_cast<void>(self->send_frame(TunnelProtocol::make_handshake_response(
                        0U, HandshakeResponse{
                                .result_code = backend_unavailable,
                                .message = message,
                            })));
                    self->clear_stream_resources();
                    self->update_state(SessionState::waiting, message);
                    return;
                }

                self->tcp_socket_.emplace(std::move(*result.socket));
                self->stream_id_ = self->next_stream_id_++;
                if (self->next_stream_id_ == 0U) {
                    self->next_stream_id_ = 1U;
                }
                if (!self->send_frame(TunnelProtocol::make_handshake_response(
                        self->stream_id_, HandshakeResponse{.result_code = 0, .message = {}}))) {
                    return;
                }
                self->update_state(SessionState::active, "Minecraft Server connected");
                self->begin_tcp_read();
            });
        });
}

void TunnelSession::begin_tcp_read() {
    if (state_ != SessionState::active || !tcp_socket_ || read_in_progress_) {
        return;
    }

    std::size_t pending{};
    try {
        pending = pending_bytes_handler_();
    } catch (const std::exception& error) {
        terminate(std::string{"Cannot inspect Steam send queue: "} + error.what(), true);
        return;
    }
    if (pending >= options_.queue_limit_bytes) {
        close_stream(close_queue_overflow, "Steam send queue limit exceeded", true);
        return;
    }

    const std::size_t high_watermark = options_.queue_limit_bytes * 3U / 4U;
    const std::size_t low_watermark = options_.queue_limit_bytes / 2U;
    if ((!read_paused_ && pending >= high_watermark) || (read_paused_ && pending > low_watermark)) {
        read_paused_ = true;
        schedule_backpressure_check();
        return;
    }
    read_paused_ = false;
    read_in_progress_ = true;

    const std::shared_ptr<TunnelSession> self = shared_from_this();
    tcp_socket_->async_read_some(
        asio::buffer(read_buffer_),
        asio::bind_executor(strand_,
                            [self](const std::error_code& error, const std::size_t transferred) {
                                self->on_tcp_read(error, transferred);
                            }));
}

void TunnelSession::schedule_backpressure_check() {
    backpressure_timer_.expires_after(backpressure_poll_interval);
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    backpressure_timer_.async_wait(
        asio::bind_executor(strand_, [self](const std::error_code& error) {
            if (!error) {
                self->begin_tcp_read();
            }
        }));
}

void TunnelSession::on_tcp_read(const std::error_code& error, const std::size_t transferred) {
    read_in_progress_ = false;
    if (state_ != SessionState::active) {
        return;
    }
    if (error) {
        if (error == asio::error::eof || error == asio::error::connection_reset ||
            error == asio::error::operation_aborted) {
            flush_aggregate();
            close_stream(close_normal, "TCP stream closed", true);
        } else {
            close_stream(close_io_error, portable_error_message("TCP read failed", error), true);
        }
        return;
    }
    if (transferred == 0U) {
        begin_tcp_read();
        return;
    }

    tcp_to_steam_bytes_.fetch_add(transferred, std::memory_order_relaxed);
    append_tcp_data(std::span<const std::byte>{read_buffer_.data(), transferred});
    begin_tcp_read();
}

void TunnelSession::append_tcp_data(const std::span<const std::byte> data) {
    aggregate_buffer_.insert(aggregate_buffer_.end(), data.begin(), data.end());
    while (aggregate_buffer_.size() >= TunnelProtocol::max_data_payload_size) {
        std::vector<std::byte> payload{
            aggregate_buffer_.begin(),
            aggregate_buffer_.begin() +
                static_cast<std::ptrdiff_t>(TunnelProtocol::max_data_payload_size)};
        aggregate_buffer_.erase(
            aggregate_buffer_.begin(),
            aggregate_buffer_.begin() +
                static_cast<std::ptrdiff_t>(TunnelProtocol::max_data_payload_size));
        if (!send_data(std::move(payload))) {
            return;
        }
    }

    if (aggregate_buffer_.empty() || aggregation_timer_active_) {
        return;
    }
    aggregation_timer_active_ = true;
    aggregation_timer_.expires_after(aggregation_delay);
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    aggregation_timer_.async_wait(
        asio::bind_executor(strand_, [self](const std::error_code& error) {
            self->aggregation_timer_active_ = false;
            if (!error) {
                self->flush_aggregate();
            }
        }));
}

void TunnelSession::flush_aggregate() {
    if (aggregate_buffer_.empty() || state_ != SessionState::active) {
        return;
    }
    std::vector<std::byte> payload = std::move(aggregate_buffer_);
    aggregate_buffer_.clear();
    aggregate_buffer_.reserve(TunnelProtocol::max_data_payload_size);
    static_cast<void>(send_data(std::move(payload)));
}

void TunnelSession::enqueue_tcp_write(std::vector<std::byte> data) {
    if (data.empty()) {
        protocol_violation("Received empty TCP data frame");
        return;
    }
    if (data.size() >
        options_.queue_limit_bytes - std::min(tcp_write_queue_bytes_, options_.queue_limit_bytes)) {
        close_stream(close_queue_overflow, "TCP write queue limit exceeded", true);
        return;
    }

    tcp_write_queue_bytes_ += data.size();
    tcp_write_queue_.push_back(std::make_shared<std::vector<std::byte>>(std::move(data)));
    begin_tcp_write();
}

void TunnelSession::begin_tcp_write() {
    if (write_in_progress_ || tcp_write_queue_.empty() || !tcp_socket_ ||
        state_ != SessionState::active) {
        return;
    }
    write_in_progress_ = true;
    const std::shared_ptr<std::vector<std::byte>> buffer = tcp_write_queue_.front();
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    asio::async_write(
        *tcp_socket_, asio::buffer(*buffer),
        asio::bind_executor(
            strand_, [self, buffer](const std::error_code& error, const std::size_t transferred) {
                self->write_in_progress_ = false;
                if (!self->tcp_write_queue_.empty() && self->tcp_write_queue_.front() == buffer) {
                    self->tcp_write_queue_bytes_ -= buffer->size();
                    self->tcp_write_queue_.pop_front();
                }
                if (self->state_ != SessionState::active) {
                    return;
                }
                if (error) {
                    self->close_stream(close_io_error,
                                       portable_error_message("TCP write failed", error), true);
                    return;
                }
                self->steam_to_tcp_bytes_.fetch_add(transferred, std::memory_order_relaxed);
                self->begin_tcp_write();
            }));
}

void TunnelSession::start_handshake_timeout() {
    handshake_timer_.expires_after(options_.handshake_timeout);
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    handshake_timer_.async_wait(asio::bind_executor(strand_, [self](const std::error_code& error) {
        if (!error && self->state_ == SessionState::handshaking) {
            self->close_stream(close_io_error, "Tunnel handshake timed out", false);
        }
    }));
}

void TunnelSession::start_health_check() {
    last_incoming_activity_ = std::chrono::steady_clock::now();
    last_ping_sent_ = last_incoming_activity_;
    schedule_health_check();
}

void TunnelSession::schedule_health_check() {
    if (state_ == SessionState::stopped) {
        return;
    }
    health_timer_.expires_after(health_check_interval);
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    health_timer_.async_wait(asio::bind_executor(strand_, [self](const std::error_code& error) {
        if (error || self->state_ == SessionState::stopped) {
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now - self->last_incoming_activity_ >= self->options_.idle_timeout) {
            self->terminate("Steam peer idle timeout", true);
            return;
        }
        if (now - self->last_incoming_activity_ >= heartbeat_interval &&
            now - self->last_ping_sent_ >= heartbeat_interval) {
            self->last_ping_sent_ = now;
            if (!self->send_frame(
                    TunnelProtocol::make_heartbeat(FrameType::ping, self->next_ping_token_++))) {
                return;
            }
        }
        self->schedule_health_check();
    }));
}

bool TunnelSession::send_frame(const Frame& frame) {
    if (state_ == SessionState::stopped) {
        return false;
    }
    try {
        const std::vector<std::byte> wire = TunnelProtocol::serialize(frame);
        send_handler_(wire);
        return true;
    } catch (const std::exception& error) {
        terminate(std::string{"Failed to send Steam message: "} + error.what(), true);
        return false;
    }
}

bool TunnelSession::send_data(std::vector<std::byte> payload) {
    if (state_ != SessionState::active || stream_id_ == 0U || payload.empty()) {
        return false;
    }
    try {
        const std::size_t pending = pending_bytes_handler_();
        if (payload.size() >
            options_.queue_limit_bytes - std::min(pending, options_.queue_limit_bytes)) {
            close_stream(close_queue_overflow, "Steam send queue limit exceeded", true);
            return false;
        }
    } catch (const std::exception& error) {
        terminate(std::string{"Cannot inspect Steam send queue: "} + error.what(), true);
        return false;
    }

    return send_frame(Frame{
        .type = FrameType::data,
        .stream_id = stream_id_,
        .payload = std::move(payload),
    });
}

void TunnelSession::protocol_violation(const std::string& reason) {
    static_cast<void>(send_frame(
        TunnelProtocol::make_error(0U, ErrorMessage{.code = protocol_error, .message = reason})));
    if (state_ != SessionState::stopped) {
        terminate("Protocol violation: " + reason, true);
    }
}

void TunnelSession::close_stream(const std::uint16_t code, const std::string& reason,
                                 const bool notify_remote) {
    if (notify_remote && stream_id_ != 0U && state_ == SessionState::active) {
        static_cast<void>(send_frame(
            TunnelProtocol::make_close(stream_id_, CloseMessage{.code = code, .message = reason})));
    }
    clear_stream_resources();
    if (state_ != SessionState::stopped) {
        update_state(SessionState::waiting, reason);
    }
}

void TunnelSession::clear_stream_resources() {
    std::error_code ignored;
    handshake_timer_.cancel(ignored);
    aggregation_timer_.cancel(ignored);
    backpressure_timer_.cancel(ignored);
    aggregation_timer_active_ = false;
    read_in_progress_ = false;
    read_paused_ = false;
    write_in_progress_ = false;

    if (connector_) {
        connector_->cancel();
        connector_.reset();
    }
    if (tcp_socket_) {
        tcp_socket_->cancel(ignored);
        tcp_socket_->shutdown(asio::ip::tcp::socket::shutdown_both, ignored);
        tcp_socket_->close(ignored);
        tcp_socket_.reset();
    }
    aggregate_buffer_.clear();
    tcp_write_queue_.clear();
    tcp_write_queue_bytes_ = 0U;
    stream_id_ = 0U;
}

void TunnelSession::terminate(const std::string& reason, const bool request_transport_close) {
    if (state_ == SessionState::stopped) {
        return;
    }
    clear_stream_resources();
    std::error_code ignored;
    health_timer_.cancel(ignored);
    update_state(SessionState::stopped, reason);
    if (request_transport_close) {
        close_transport_handler_(transport_close_reason, reason);
    }
}

void TunnelSession::update_state(const SessionState state, const std::string& reason) {
    state_ = state;
    if (state_handler_) {
        state_handler_(state, reason);
    }
}

} // namespace steam_tunnel
