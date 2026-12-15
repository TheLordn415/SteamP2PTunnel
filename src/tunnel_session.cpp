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

constexpr std::uint16_t handshake_rejected = 1;
constexpr std::uint16_t backend_unavailable = 2;
constexpr std::uint16_t close_normal = 0;
constexpr std::uint16_t close_io_error = 1;
constexpr std::uint16_t close_queue_overflow = 2;
constexpr std::uint16_t protocol_error = 1;
constexpr int transport_close_reason = 1000;
constexpr auto heartbeat_interval = std::chrono::milliseconds{15000};
constexpr auto health_check_interval = std::chrono::milliseconds{1000};
constexpr auto aggregation_delay = std::chrono::milliseconds{2};
constexpr auto backpressure_poll_interval = std::chrono::milliseconds{10};
constexpr std::chrono::microseconds tcp_queue_pause = std::chrono::milliseconds{50};
constexpr std::chrono::microseconds tcp_queue_resume = std::chrono::milliseconds{25};
constexpr auto udp_max_send_wait = std::chrono::milliseconds{50};
constexpr auto microseconds_per_second = std::chrono::microseconds{std::chrono::seconds{1}}.count();

std::chrono::microseconds pending_send_wait(const SendQueueStatus& queue) {
    auto wait = queue.estimated_wait.value_or(std::chrono::microseconds::zero());
    if (queue.rate_bytes_per_second > 0) {
        // Unacknowledged bytes are already in flight.
        const auto pending_us = queue.pending_bytes * microseconds_per_second /
                                static_cast<std::uint64_t>(queue.rate_bytes_per_second);
        wait = std::max(wait, std::chrono::microseconds{static_cast<std::int64_t>(pending_us)});
    }
    return wait;
}

std::string portable_error_message(const std::string_view context, const std::error_code& error) {
    return std::string{context} + " (error " + std::to_string(error.value()) + ')';
}

} // namespace

std::string_view channel_state_name(const ChannelState state) noexcept {
    switch (state) {
    case ChannelState::disabled:
        return "disabled";
    case ChannelState::idle:
        return "idle";
    case ChannelState::opening:
        return "opening";
    case ChannelState::active:
        return "active";
    case ChannelState::error:
        return "error";
    }
    return "unknown";
}

TunnelSession::TunnelSession(asio::io_context& io_context, TunnelSessionOptions options,
                             SendHandler send_handler, SendQueueHandler send_queue_handler,
                             CloseTransportHandler close_transport_handler,
                             StateHandler state_handler, ReadyHandler ready_handler,
                             UdpDeliveryHandler udp_delivery_handler)
    : io_context_{io_context}, strand_{asio::make_strand(io_context)}, options_{std::move(options)},
      send_handler_{std::move(send_handler)},
      send_queue_handler_{std::move(send_queue_handler)},
      close_transport_handler_{std::move(close_transport_handler)},
      state_handler_{std::move(state_handler)}, ready_handler_{std::move(ready_handler)},
      udp_delivery_handler_{std::move(udp_delivery_handler)}, handshake_timer_{strand_},
      health_timer_{strand_}, aggregation_timer_{strand_}, backpressure_timer_{strand_},
      last_incoming_activity_{std::chrono::steady_clock::now()},
      last_ping_sent_{last_incoming_activity_} {
    if (options_.remote_steam_id == 0U || !send_handler_ || !send_queue_handler_ ||
        !close_transport_handler_) {
        throw std::invalid_argument("TunnelSession requires valid peer and transport callbacks");
    }
    if (options_.target_host.empty() || options_.target_port == 0U ||
        options_.handshake_timeout <= std::chrono::seconds::zero() ||
        options_.idle_timeout < options_.handshake_timeout ||
        options_.queue_limit_bytes < TunnelProtocol::max_tcp_data_payload_size) {
        throw std::invalid_argument("TunnelSession options are invalid");
    }
    aggregate_buffer_.reserve(TunnelProtocol::max_tcp_data_payload_size);
}

void TunnelSession::start() {
    if (started_.exchange(true)) {
        throw std::logic_error("TunnelSession is already started");
    }
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    asio::post(strand_, [self] {
        self->start_health_check();
        if (self->options_.role == SessionRole::client) {
            const SessionOpenRequest request{
                .application_version = self->options_.application_version,
                .connection_type = self->options_.connection_type,
                .session_nonce = self->options_.session_nonce,
            };
            self->update_state(SessionState::handshaking, "Opening peer session");
            if (self->send_frame(TunnelProtocol::make_session_open(request))) {
                self->start_handshake_timeout();
            }
        }
    });
}

bool TunnelSession::try_attach_client_socket(asio::ip::tcp::socket socket) {
    if (options_.role != SessionRole::client || !supports_tcp(options_.connection_type) ||
        !peer_ready_ || tcp_slot_claimed_.exchange(true)) {
        return false;
    }

    const std::shared_ptr<TunnelSession> self = shared_from_this();
    asio::post(strand_, [self, socket = std::move(socket)]() mutable {
        if (self->state_ == SessionState::stopped || !self->peer_ready_ ||
            self->tcp_channel_id_ != 0U) {
            std::error_code ignored;
            socket.close(ignored);
            self->tcp_slot_claimed_ = false;
            return;
        }
        self->tcp_socket_.emplace(std::move(socket));
        self->tcp_channel_id_ = self->next_tcp_channel_id_++;
        if (self->next_tcp_channel_id_ == 0U) {
            self->next_tcp_channel_id_ = 1U;
        }
        self->update_observable_state("Opening target TCP connection");
        if (self->send_frame(TunnelProtocol::make_tcp_open(self->tcp_channel_id_))) {
            self->start_handshake_timeout();
        }
    });
    return true;
}

void TunnelSession::receive_local_udp_datagram(const std::span<const std::byte> datagram) {
    if (!supports_udp(options_.connection_type)) {
        record_udp_drop(UdpDropReason::not_ready);
        return;
    }
    if (datagram.size() > TunnelProtocol::max_udp_datagram_payload_size) {
        record_udp_drop(UdpDropReason::invalid_size);
        return;
    }
    const auto epoch = latency_epoch_.load(std::memory_order_relaxed);
    const auto timing = epoch % 2 != 0
                            ? std::optional{BatchTiming{std::chrono::steady_clock::now(), epoch}}
                            : std::nullopt;
    std::vector<std::byte> owned{datagram.begin(), datagram.end()};
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    asio::post(strand_, [self, datagram = std::move(owned), timing]() mutable {
        self->send_udp_datagram(std::move(datagram), timing);
    });
}

void TunnelSession::record_udp_drop(const UdpDropReason reason) {
    udp_dropped_datagrams_.fetch_add(1U, std::memory_order_relaxed);
    const auto epoch = latency_epoch_.load(std::memory_order_relaxed);
    if (epoch % 2 == 0)
        return;
    std::scoped_lock lock{latency_mutex_};
    if (epoch == latency_epoch_.load(std::memory_order_relaxed))
        ++udp_latency_samples_.drops[static_cast<std::size_t>(reason)];
}

void TunnelSession::receive_wire_message(const std::span<const std::byte> wire_message,
                                        const std::optional<TransportReceiveTiming> timing) {
    receive_owned_wire_message({wire_message.begin(), wire_message.end()}, timing);
}

void TunnelSession::receive_owned_wire_message(std::vector<std::byte> wire_message,
                                               const std::optional<TransportReceiveTiming> timing) {
    const auto epoch = latency_epoch_.load(std::memory_order_relaxed);
    const auto incoming =
        timing && epoch % 2 != 0
            ? std::optional{IncomingTiming{*timing, epoch, std::chrono::steady_clock::now()}}
            : std::nullopt;
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    asio::post(strand_, [self, wire_message = std::move(wire_message), incoming]() mutable {
        self->handle_wire_message(std::move(wire_message), incoming);
    });
}

void TunnelSession::set_latency_diagnostics(const bool enabled) {
    std::scoped_lock lock{latency_mutex_};
    const auto epoch = latency_epoch_.load(std::memory_order_relaxed);
    if ((epoch % 2 != 0) != enabled) {
        tcp_latency_samples_ = {};
        udp_latency_samples_ = {};
        latency_epoch_.store(epoch + 1, std::memory_order_relaxed);
    }
}

TcpLatencySamples TunnelSession::take_tcp_latency_samples() {
    std::scoped_lock lock{latency_mutex_};
    return std::exchange(tcp_latency_samples_, {});
}

UdpLatencySamples TunnelSession::take_udp_latency_samples() {
    std::scoped_lock lock{latency_mutex_};
    return std::exchange(udp_latency_samples_, {});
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

ChannelState TunnelSession::tcp_state() const noexcept {
    if (!supports_tcp(options_.connection_type)) {
        return ChannelState::disabled;
    }
    if (tcp_active_) {
        return ChannelState::active;
    }
    return tcp_slot_claimed_ ? ChannelState::opening : ChannelState::idle;
}

ChannelState TunnelSession::udp_state() const noexcept {
    if (!supports_udp(options_.connection_type)) {
        return ChannelState::disabled;
    }
    if (udp_error_) {
        return ChannelState::error;
    }
    if (udp_preparing_) {
        return ChannelState::opening;
    }
    return udp_active_ ? ChannelState::active : ChannelState::idle;
}

std::uint64_t TunnelSession::remote_steam_id() const noexcept { return options_.remote_steam_id; }

TunnelSessionStatistics TunnelSession::statistics() const noexcept {
    return {
        .tcp_to_steam_bytes = tcp_to_steam_bytes_,
        .steam_to_tcp_bytes = steam_to_tcp_bytes_,
        .udp_to_steam_bytes = udp_to_steam_bytes_,
        .steam_to_udp_bytes = steam_to_udp_bytes_,
        .udp_to_steam_datagrams = udp_to_steam_datagrams_,
        .steam_to_udp_datagrams = steam_to_udp_datagrams_,
        .udp_dropped_datagrams = udp_dropped_datagrams_,
    };
}

void TunnelSession::handle_wire_message(std::vector<std::byte> wire_message,
                                        const std::optional<IncomingTiming>& timing) {
    if (state_ == SessionState::stopped) {
        return;
    }
    try {
        Frame frame = TunnelProtocol::deserialize(wire_message);
        last_incoming_activity_ = std::chrono::steady_clock::now();
        handle_frame(std::move(frame), timing);
    } catch (const ProtocolError& error) {
        protocol_violation(error.what());
    }
}

void TunnelSession::handle_frame(Frame frame, const std::optional<IncomingTiming>& timing) {
    switch (frame.type) {
    case FrameType::session_open:
        handle_session_open(frame);
        break;
    case FrameType::session_open_response:
        handle_session_open_response(frame);
        break;
    case FrameType::tcp_open:
        handle_tcp_open(frame);
        break;
    case FrameType::tcp_open_response:
        handle_tcp_open_response(frame);
        break;
    case FrameType::tcp_data:
        handle_tcp_data(std::move(frame), timing);
        break;
    case FrameType::tcp_close:
        handle_tcp_close(frame);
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
    case FrameType::udp_datagram:
        handle_udp_datagram(std::move(frame), timing);
        break;
    default:
        protocol_violation("Unsupported frame type");
        break;
    }
}

void TunnelSession::handle_session_open(const Frame& frame) {
    if (options_.role != SessionRole::host || peer_ready_) {
        protocol_violation("Unexpected session open request");
        return;
    }
    const SessionOpenRequest request = TunnelProtocol::parse_session_open(frame);
    if (request.application_version != options_.application_version ||
        request.connection_type != options_.connection_type ||
        request.session_nonce != options_.session_nonce) {
        static_cast<void>(send_frame(TunnelProtocol::make_result(
            FrameType::session_open_response, 0U,
            ResultMessage{.result_code = handshake_rejected,
                          .message = "Session identity, version, or connection type mismatch"})));
        terminate("Rejected incompatible or unauthorized handshake", true);
        return;
    }
    if (supports_udp(options_.connection_type)) {
        begin_host_udp_prepare();
        return;
    }
    complete_host_session_open({});
}

void TunnelSession::complete_host_session_open(const std::error_code& error) {
    if (state_ == SessionState::stopped || peer_ready_) {
        return;
    }
    udp_preparing_ = false;
    if (error) {
        udp_error_ = true;
        const std::string message =
            portable_error_message("Target UDP endpoint unavailable", error);
        static_cast<void>(send_frame(TunnelProtocol::make_result(
            FrameType::session_open_response, 0U,
            ResultMessage{.result_code = backend_unavailable, .message = message})));
        terminate(message, true);
        return;
    }
    peer_ready_ = true;
    if (!send_frame(TunnelProtocol::make_result(FrameType::session_open_response, 0U,
                                                ResultMessage{.result_code = 0U, .message = {}}))) {
        return;
    }
    update_observable_state("Peer session established");
}

void TunnelSession::handle_session_open_response(const Frame& frame) {
    if (options_.role != SessionRole::client || peer_ready_) {
        protocol_violation("Unexpected session open response");
        return;
    }
    const ResultMessage response = TunnelProtocol::parse_result(frame);
    std::error_code ignored;
    handshake_timer_.cancel(ignored);
    if (response.result_code != 0U) {
        terminate(response.message.empty() ? "Host rejected the peer session" : response.message,
                  true);
        return;
    }
    peer_ready_ = true;
    update_observable_state("Peer session established");
    if (ready_handler_) {
        ready_handler_();
    }
}

void TunnelSession::handle_tcp_open(const Frame& frame) {
    if (options_.role != SessionRole::host || !peer_ready_ ||
        !supports_tcp(options_.connection_type) || tcp_channel_id_ != 0U) {
        protocol_violation("Unexpected TCP open request");
        return;
    }
    tcp_channel_id_ = frame.channel_id;
    tcp_slot_claimed_ = true;
    update_observable_state("Opening target TCP server connection");
    begin_host_backend_connect(frame.channel_id);
}

void TunnelSession::handle_tcp_open_response(const Frame& frame) {
    if (options_.role != SessionRole::client || !peer_ready_ || tcp_active_ ||
        frame.channel_id != tcp_channel_id_) {
        protocol_violation("Unexpected TCP open response");
        return;
    }
    const ResultMessage response = TunnelProtocol::parse_result(frame);
    std::error_code ignored;
    handshake_timer_.cancel(ignored);
    if (response.result_code != 0U) {
        close_stream(response.result_code,
                     response.message.empty() ? "Host rejected the TCP channel" : response.message,
                     false);
        return;
    }
    tcp_active_ = true;
    update_observable_state("TCP channel established");
    begin_tcp_read();
}

void TunnelSession::handle_tcp_data(Frame frame, const std::optional<IncomingTiming>& timing) {
    if (!tcp_active_ || frame.channel_id != tcp_channel_id_) {
        protocol_violation("TCP data references an inactive channel");
        return;
    }
    enqueue_tcp_write(std::move(frame.payload), timing);
}

void TunnelSession::handle_tcp_close(const Frame& frame) {
    const CloseMessage close = TunnelProtocol::parse_tcp_close(frame);
    if (frame.channel_id != tcp_channel_id_ || tcp_channel_id_ == 0U) {
        protocol_violation("TCP close references an inactive channel");
        return;
    }
    close_stream(close.code, close.message.empty() ? "Remote TCP channel closed" : close.message,
                 false);
}

void TunnelSession::handle_udp_datagram(Frame frame, const std::optional<IncomingTiming>& timing) {
    if (!supports_udp(options_.connection_type) || frame.channel_id != TunnelProtocol::udp_channel_id) {
        protocol_violation("UDP datagram references an unavailable channel");
        return;
    }
    if (!peer_ready_) {
        // In BOTH, a datagram can overtake the Host's reliable session-open response.
        if (options_.role == SessionRole::client && options_.connection_type == ConnectionType::both)
            record_udp_drop(UdpDropReason::not_ready);
        else
            protocol_violation("UDP datagram references an unavailable channel");
        return;
    }
    UdpForwarder::WriteTimingHandler write_timing;
    if (timing) {
        const auto queued_at = std::chrono::steady_clock::now();
        const auto weak = weak_from_this();
        write_timing = [weak, timing = *timing, queued_at](auto started, auto finished,
                                                           std::size_t outstanding) {
            if (const auto self = weak.lock())
                self->record_udp_write(timing, queued_at, started, finished, outstanding);
        };
        std::scoped_lock lock{latency_mutex_};
        if (timing->epoch == latency_epoch_.load(std::memory_order_relaxed)) {
            using std::chrono::duration_cast;
            using std::chrono::microseconds;
            auto& samples = udp_latency_samples_;
            ++samples.rx_datagrams;
            samples.rx_bytes += frame.payload.size();
            samples.poll_to_dispatch.add(
                duration_cast<microseconds>(timing->dispatched_at - timing->transport.polled_at));
            samples.dispatch_to_forwarder.add(
                duration_cast<microseconds>(queued_at - timing->dispatched_at));
            if (const auto wait = timing->transport.steam_receive_wait) {
                if (samples.steam_receive_wait.count == 0 ||
                    *wait > samples.steam_receive_wait.peak) {
                    samples.receive_peak_poll = timing->transport.poll;
                    samples.receive_peak_at = timing->transport.polled_at;
                }
                samples.steam_receive_wait.add(*wait);
                samples.steam_receive_over_20ms += *wait > std::chrono::milliseconds{20};
                samples.steam_receive_over_50ms += *wait > std::chrono::milliseconds{50};
                samples.steam_receive_over_100ms += *wait > std::chrono::milliseconds{100};
            }
        }
    }
    std::optional<UdpDropReason> drop = UdpDropReason::local_unavailable;
    if (options_.role == SessionRole::host && host_udp_forwarder_) {
        drop = host_udp_forwarder_->try_send(frame.payload, std::move(write_timing));
    } else if (options_.role == SessionRole::client && udp_delivery_handler_) {
        drop = udp_delivery_handler_(frame.payload, std::move(write_timing));
    }
    if (drop) {
        record_udp_drop(*drop);
        return;
    }
    steam_to_udp_datagrams_.fetch_add(1U, std::memory_order_relaxed);
    steam_to_udp_bytes_.fetch_add(frame.payload.size(), std::memory_order_relaxed);
    udp_active_ = true;
    udp_error_ = false;
    update_observable_state("UDP datagram forwarded locally", SessionEventKind::udp_to_local);
}

void TunnelSession::record_udp_write(const IncomingTiming& timing,
                                     const std::chrono::steady_clock::time_point queued_at,
                                     const std::chrono::steady_clock::time_point started,
                                     const std::chrono::steady_clock::time_point finished,
                                     const std::size_t outstanding) {
    std::scoped_lock lock{latency_mutex_};
    if (timing.epoch != latency_epoch_.load(std::memory_order_relaxed))
        return;
    using std::chrono::duration_cast;
    using std::chrono::microseconds;
    udp_latency_samples_.write_queue_wait.add(duration_cast<microseconds>(started - queued_at));
    udp_latency_samples_.socket_write.add(duration_cast<microseconds>(finished - started));
    udp_latency_samples_.write_queue_depth_peak =
        std::max(udp_latency_samples_.write_queue_depth_peak, outstanding);
    if (const auto wait = timing.transport.steam_receive_wait)
        udp_latency_samples_.steam_to_socket.add(
            *wait + duration_cast<microseconds>(finished - timing.transport.polled_at));
}

void TunnelSession::handle_error(const Frame& frame) {
    const ErrorMessage error = TunnelProtocol::parse_error(frame);
    const std::string reason = error.message.empty() ? "Remote protocol error" : error.message;
    if (frame.channel_id == 0U) {
        terminate(reason, true);
        return;
    }
    if (frame.channel_id == tcp_channel_id_ && tcp_channel_id_ != 0U) {
        close_stream(error.code, reason, false);
        return;
    }
    protocol_violation("Error frame references an inactive stream");
}

void TunnelSession::begin_host_backend_connect(const std::uint32_t channel_id) {
    connector_ = std::make_shared<TcpConnector>(io_context_);
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    connector_->connect(
        options_.target_host, options_.target_port, options_.handshake_timeout,
        [self, channel_id](TcpConnectResult result) mutable {
            asio::post(self->strand_, [self, channel_id, result = std::move(result)]() mutable {
                if (self->state_ == SessionState::stopped || self->tcp_channel_id_ != channel_id) {
                    return;
                }
                self->connector_.reset();
                if (result.error || !result.socket) {
                    const std::string message =
                        result.error
                            ? portable_error_message("Target TCP server unavailable", result.error)
                            : "Target TCP server connection returned no socket";
                    static_cast<void>(self->send_frame(
                        TunnelProtocol::make_result(FrameType::tcp_open_response, channel_id,
                                                    ResultMessage{
                                                        .result_code = backend_unavailable,
                                                        .message = message,
                                                    })));
                    self->clear_stream_resources();
                    self->update_observable_state(message);
                    return;
                }
                self->tcp_socket_.emplace(std::move(*result.socket));
                self->tcp_active_ = true;
                if (!self->send_frame(TunnelProtocol::make_result(
                        FrameType::tcp_open_response, channel_id,
                        ResultMessage{.result_code = 0U, .message = {}}))) {
                    return;
                }
                self->update_observable_state("Target TCP server connected");
                self->begin_tcp_read();
            });
        });
}

void TunnelSession::begin_host_udp_prepare() {
    udp_preparing_ = true;
    udp_error_ = false;
    host_udp_forwarder_ = std::make_shared<UdpForwarder>(io_context_);
    const std::weak_ptr<TunnelSession> weak = weak_from_this();
    try {
        host_udp_forwarder_->start_host(
            options_.target_host, options_.target_port,
            [weak](const std::span<const std::byte> datagram) {
                if (const std::shared_ptr<TunnelSession> self = weak.lock()) {
                    self->receive_local_udp_datagram(datagram);
                }
            },
            [weak](const std::error_code& error) {
                if (const std::shared_ptr<TunnelSession> self = weak.lock()) {
                    asio::post(self->strand_,
                               [self, error] { self->complete_host_session_open(error); });
                }
            },
            [weak](const std::string& reason) {
                if (const std::shared_ptr<TunnelSession> self = weak.lock()) {
                    asio::post(self->strand_, [self, reason] {
                        self->udp_active_ = false;
                        self->udp_error_ = true;
                        self->update_observable_state(reason, SessionEventKind::udp_runtime_error);
                    });
                }
            },
            [weak](const UdpDropReason reason) {
                if (const std::shared_ptr<TunnelSession> self = weak.lock()) {
                    self->record_udp_drop(reason);
                }
            });
    } catch (const std::exception&) {
        complete_host_session_open(std::make_error_code(std::errc::invalid_argument));
    }
}

void TunnelSession::begin_tcp_read() {
    if (!tcp_active_ || !tcp_socket_ || read_in_progress_) {
        return;
    }

    SendQueueStatus queue;
    try {
        queue = send_queue_handler_(DeliveryMode::reliable);
    } catch (const std::exception& error) {
        terminate(std::string{"Cannot inspect Steam send queue: "} + error.what(), true);
        return;
    }
    const auto buffered = queue.buffered_bytes();
    if (buffered >= options_.queue_limit_bytes) {
        close_stream(close_queue_overflow, "Steam send queue limit exceeded", true);
        return;
    }

    const std::size_t high_watermark = options_.queue_limit_bytes * 3U / 4U;
    const std::size_t low_watermark = options_.queue_limit_bytes / 2U;

    const auto wait = pending_send_wait(queue);
    const auto reserved = aggregate_buffer_.size() + TunnelProtocol::header_size;
    const auto byte_budget = options_.queue_limit_bytes - buffered;
    auto wire_budget = byte_budget;
    if (queue.rate_bytes_per_second > 0) {
        const auto rate = static_cast<std::uint64_t>(queue.rate_bytes_per_second);
        const auto remaining_us = tcp_queue_pause - std::min(wait, tcp_queue_pause);
        const auto time_budget = static_cast<std::size_t>(rate * remaining_us.count() /
                                                          microseconds_per_second);
        // A packet-sized allowance avoids tiny reads when the remaining time budget is small.
        constexpr std::size_t minimum_wire_budget = 1200;
        wire_budget = std::min(byte_budget, std::max(time_budget, minimum_wire_budget));
    }

    const bool blocked_by_bytes =
        read_paused_ ? buffered > low_watermark : buffered >= high_watermark;
    const bool blocked_by_delay = read_paused_ ? wait > tcp_queue_resume : wait >= tcp_queue_pause;
    const bool blocked_by_budget = wire_budget <= reserved;
    const bool should_pause = blocked_by_bytes || blocked_by_delay || blocked_by_budget;
    if (const auto epoch = latency_epoch_.load(std::memory_order_relaxed);
        epoch % 2 != 0 && (should_pause || read_paused_)) {
        const auto now = std::chrono::steady_clock::now();
        if (!read_pause_timing_ || read_pause_timing_->epoch != epoch)
            read_pause_timing_ = BatchTiming{now, epoch};
        std::scoped_lock lock{latency_mutex_};
        if (epoch == latency_epoch_.load(std::memory_order_relaxed)) {
            tcp_latency_samples_.read_pause_starts += should_pause && !read_paused_;
            tcp_latency_samples_.read_delay_checks += blocked_by_delay;
            tcp_latency_samples_.read_byte_checks += blocked_by_bytes;
            tcp_latency_samples_.read_budget_checks += blocked_by_budget;
            const auto elapsed = now - read_pause_timing_->started;
            tcp_latency_samples_.read_pause_age.add(
                std::chrono::duration_cast<std::chrono::microseconds>(elapsed));
        }
    }
    if (should_pause) {
        read_paused_ = true;
        schedule_backpressure_check();
        return;
    }
    read_paused_ = false;
    read_pause_timing_.reset();
    read_in_progress_ = true;

    const std::shared_ptr<TunnelSession> self = shared_from_this();
    tcp_socket_->async_read_some(
        asio::buffer(read_buffer_.data(), std::min(read_buffer_.size(), wire_budget - reserved)),
        asio::bind_executor(strand_,
                            [self](const std::error_code& error, const std::size_t transferred) {
                                self->on_tcp_read(error, transferred);
                            }));
}

void TunnelSession::schedule_backpressure_check() {
    backpressure_timer_.expires_after(backpressure_poll_interval);
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    const auto epoch = latency_epoch_.load(std::memory_order_relaxed);
    const auto deadline = backpressure_timer_.expiry();
    backpressure_timer_.async_wait(
        asio::bind_executor(strand_, [self, epoch, deadline](const std::error_code& error) {
            if (!error) {
                self->record_timer_lateness(&TcpLatencySamples::read_retry_late, {deadline, epoch});
                self->begin_tcp_read();
            }
        }));
}

void TunnelSession::on_tcp_read(const std::error_code& error, const std::size_t transferred) {
    read_in_progress_ = false;
    if (!tcp_active_) {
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
    const auto epoch = latency_epoch_.load(std::memory_order_relaxed);
    const auto read_at = epoch % 2 != 0 ? std::optional{std::chrono::steady_clock::now()}
                                       : std::nullopt;
    if (read_at && aggregate_buffer_.empty())
        batch_timing_ = BatchTiming{*read_at, epoch};
    aggregate_buffer_.insert(aggregate_buffer_.end(), data.begin(), data.end());
    const std::size_t payload_limit =
        std::min(TunnelProtocol::max_tcp_data_payload_size,
                 options_.queue_limit_bytes - TunnelProtocol::header_size);
    while (aggregate_buffer_.size() >= payload_limit) {
        std::vector<std::byte> payload{aggregate_buffer_.begin(),
                                       aggregate_buffer_.begin() +
                                           static_cast<std::ptrdiff_t>(payload_limit)};
        aggregate_buffer_.erase(aggregate_buffer_.begin(),
                                aggregate_buffer_.begin() +
                                    static_cast<std::ptrdiff_t>(payload_limit));
        if (!send_data(std::move(payload))) {
            return;
        }
        batch_timing_.reset();
        if (read_at && !aggregate_buffer_.empty())
            batch_timing_ = BatchTiming{*read_at, epoch};
    }

    if (aggregate_buffer_.empty() || aggregation_timer_active_) {
        return;
    }
    aggregation_timer_active_ = true;
    aggregation_timer_.expires_after(aggregation_delay);
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    const auto deadline = aggregation_timer_.expiry();
    aggregation_timer_.async_wait(asio::bind_executor(strand_, [self, epoch, deadline](
                                                                   const std::error_code& error) {
        self->aggregation_timer_active_ = false;
        if (!error) {
            self->record_timer_lateness(&TcpLatencySamples::batch_timer_late, {deadline, epoch});
            self->flush_aggregate();
        }
    }));
}

void TunnelSession::flush_aggregate() {
    if (aggregate_buffer_.empty() || !tcp_active_) {
        return;
    }
    std::vector<std::byte> payload = std::move(aggregate_buffer_);
    aggregate_buffer_.clear();
    aggregate_buffer_.reserve(TunnelProtocol::max_tcp_data_payload_size);
    static_cast<void>(send_data(std::move(payload)));
    batch_timing_.reset();
}

void TunnelSession::enqueue_tcp_write(std::vector<std::byte> data,
                                      const std::optional<IncomingTiming>& timing) {
    if (data.empty()) {
        protocol_violation("Received empty TCP data frame");
        return;
    }
    if (data.size() >
        options_.queue_limit_bytes - std::min(tcp_write_queue_bytes_, options_.queue_limit_bytes)) {
        close_stream(close_queue_overflow, "TCP write queue limit exceeded", true);
        return;
    }

    const auto queued_at =
        timing ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    tcp_write_queue_bytes_ += data.size();
    tcp_write_queue_.push_back(std::make_shared<TcpWrite>(std::move(data), timing, queued_at));
    if (timing) {
        std::scoped_lock lock{latency_mutex_};
        if (timing->epoch == latency_epoch_.load(std::memory_order_relaxed)) {
            auto& samples = tcp_latency_samples_;
            using std::chrono::duration_cast;
            using std::chrono::microseconds;
            samples.poll_to_dispatch.add(
                duration_cast<microseconds>(timing->dispatched_at - timing->transport.polled_at));
            samples.dispatch_to_write_queue.add(
                duration_cast<microseconds>(queued_at - timing->dispatched_at));
            if (const auto wait = timing->transport.steam_receive_wait) {
                if (samples.steam_receive_wait.count == 0 ||
                    *wait > samples.steam_receive_wait.peak) {
                    samples.receive_peak_poll = timing->transport.poll;
                    samples.receive_peak_at = timing->transport.polled_at;
                }
                samples.steam_receive_wait.add(*wait);
                samples.steam_receive_over_20ms += *wait > std::chrono::milliseconds{20};
                samples.steam_receive_over_50ms += *wait > std::chrono::milliseconds{50};
                samples.steam_receive_over_100ms += *wait > std::chrono::milliseconds{100};
            }
            samples.write_queue_peak_bytes =
                std::max(samples.write_queue_peak_bytes, tcp_write_queue_bytes_);
            samples.write_queue_peak_frames =
                std::max(samples.write_queue_peak_frames, tcp_write_queue_.size());
        }
    }
    begin_tcp_write();
}

void TunnelSession::begin_tcp_write() {
    if (write_in_progress_ || tcp_write_queue_.empty() || !tcp_socket_ || !tcp_active_) {
        return;
    }
    write_in_progress_ = true;
    const auto write = tcp_write_queue_.front();
    const auto started = write->timing ? std::chrono::steady_clock::now()
                                       : std::chrono::steady_clock::time_point{};
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    asio::async_write(
        *tcp_socket_, asio::buffer(write->data),
        asio::bind_executor(
            strand_, [self, write, started](const std::error_code& error,
                                            const std::size_t transferred) {
                self->write_in_progress_ = false;
                if (!self->tcp_write_queue_.empty() && self->tcp_write_queue_.front() == write) {
                    self->tcp_write_queue_bytes_ -= write->data.size();
                    self->tcp_write_queue_.pop_front();
                }
                if (!self->tcp_active_) {
                    return;
                }
                if (error) {
                    self->close_stream(close_io_error,
                                       portable_error_message("TCP write failed", error), true);
                    return;
                }
                if (write->timing)
                    self->record_tcp_write(*write, started);
                self->steam_to_tcp_bytes_.fetch_add(transferred, std::memory_order_relaxed);
                self->begin_tcp_write();
            }));
}

void TunnelSession::record_tcp_write(const TcpWrite& write,
                                     const std::chrono::steady_clock::time_point started) {
    const auto& timing = *write.timing;
    const auto finished = std::chrono::steady_clock::now();
    std::scoped_lock lock{latency_mutex_};
    if (timing.epoch != latency_epoch_.load(std::memory_order_relaxed))
        return;
    using std::chrono::duration_cast;
    using std::chrono::microseconds;
    tcp_latency_samples_.tcp_write_queue_wait.add(
        duration_cast<microseconds>(started - write.queued_at));
    tcp_latency_samples_.poll_to_tcp_write.add(
        duration_cast<microseconds>(started - timing.transport.polled_at));
    tcp_latency_samples_.tcp_write.add(duration_cast<microseconds>(finished - started));
    tcp_latency_samples_.bytes_written += write.data.size();
    if (const auto wait = timing.transport.steam_receive_wait) {
        tcp_latency_samples_.steam_to_tcp.add(
            *wait + duration_cast<microseconds>(finished - timing.transport.polled_at));
    }
}

void TunnelSession::record_timer_lateness(LatencySamples TcpLatencySamples::* samples,
                                          const BatchTiming& timer) {
    if (timer.epoch % 2 == 0)
        return;
    const auto elapsed = std::chrono::steady_clock::now() - timer.started;
    std::scoped_lock lock{latency_mutex_};
    if (timer.epoch == latency_epoch_.load(std::memory_order_relaxed))
        (tcp_latency_samples_.*samples)
            .add(std::max(std::chrono::microseconds::zero(),
                          std::chrono::duration_cast<std::chrono::microseconds>(elapsed)));
}

void TunnelSession::start_handshake_timeout() {
    handshake_timer_.expires_after(options_.handshake_timeout);
    const std::shared_ptr<TunnelSession> self = shared_from_this();
    handshake_timer_.async_wait(asio::bind_executor(strand_, [self](const std::error_code& error) {
        if (!error && !self->peer_ready_) {
            self->terminate("Peer session handshake timed out", true);
        } else if (!error && self->tcp_channel_id_ != 0U && !self->tcp_active_) {
            self->close_stream(close_io_error, "TCP channel open timed out", true);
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
    const auto idle = std::chrono::duration_cast<std::chrono::milliseconds>(options_.idle_timeout);
    health_timer_.expires_after(std::min(health_check_interval, idle / 6));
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
        // A valid short idle timeout still needs multiple opportunities to receive a pong.
        const auto heartbeat = std::min(
            heartbeat_interval,
            std::chrono::duration_cast<std::chrono::milliseconds>(self->options_.idle_timeout) / 3);
        if (now - self->last_incoming_activity_ >= heartbeat &&
            now - self->last_ping_sent_ >= heartbeat) {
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
        return send_handler_(wire, DeliveryMode::reliable) == SendOutcome::queued;
    } catch (const std::exception& error) {
        terminate(std::string{"Failed to send Steam message: "} + error.what(), true);
        return false;
    }
}

void TunnelSession::send_udp_datagram(std::vector<std::byte> datagram,
                                      const std::optional<BatchTiming> timing) {
    if (state_ == SessionState::stopped || !peer_ready_) {
        record_udp_drop(UdpDropReason::not_ready);
        return;
    }
    const auto started =
        timing ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const auto size = datagram.size();
    try {
        const auto queue = send_queue_handler_(DeliveryMode::unreliable_no_delay);
        const auto queue_limit = queue.dedicated_udp_lane
                                     ? udp_lane_queue_limit(options_.queue_limit_bytes)
                                     : options_.queue_limit_bytes;
        const auto buffered = queue.buffered_bytes();
        if (size + TunnelProtocol::header_size >
            queue_limit - std::min(buffered, queue_limit)) {
            record_udp_drop(UdpDropReason::steam_queue_limit);
            return;
        }
        if (pending_send_wait(queue) >= udp_max_send_wait) {
            record_udp_drop(UdpDropReason::steam_queue_delay);
            return;
        }
        const auto wire = TunnelProtocol::serialize(Frame{
            .type = FrameType::udp_datagram,
            .channel_id = TunnelProtocol::udp_channel_id,
            .payload = std::move(datagram),
        });
        if (send_handler_(wire, DeliveryMode::unreliable_no_delay) == SendOutcome::dropped) {
            record_udp_drop(UdpDropReason::steam_rejected);
            return;
        }
    } catch (const std::exception& error) {
        terminate(std::string{"Failed to send Steam message: "} + error.what(), true);
        return;
    }
    if (timing) {
        const auto finished = std::chrono::steady_clock::now();
        std::scoped_lock lock{latency_mutex_};
        if (timing->epoch == latency_epoch_.load(std::memory_order_relaxed)) {
            using std::chrono::duration_cast;
            using std::chrono::microseconds;
            auto& samples = udp_latency_samples_;
            samples.local_to_steam.add(duration_cast<microseconds>(finished - timing->started));
            samples.steam_submit.add(duration_cast<microseconds>(finished - started));
            ++samples.tx_datagrams;
            samples.tx_bytes += size;
        }
    }
    udp_to_steam_datagrams_.fetch_add(1U, std::memory_order_relaxed);
    udp_to_steam_bytes_.fetch_add(size, std::memory_order_relaxed);
    udp_active_ = true;
    udp_error_ = false;
    update_observable_state("UDP datagram forwarded to Steam", SessionEventKind::udp_to_steam);
}

bool TunnelSession::send_data(std::vector<std::byte> payload) {
    if (!tcp_active_ || tcp_channel_id_ == 0U || payload.empty()) {
        return false;
    }
    const auto started =
        batch_timing_ ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const auto payload_size = payload.size();
    try {
        const auto pending = send_queue_handler_(DeliveryMode::reliable).buffered_bytes();
        if (payload.size() + TunnelProtocol::header_size >
            options_.queue_limit_bytes - std::min(pending, options_.queue_limit_bytes)) {
            close_stream(close_queue_overflow, "Steam send queue limit exceeded", true);
            return false;
        }
    } catch (const std::exception& error) {
        terminate(std::string{"Cannot inspect Steam send queue: "} + error.what(), true);
        return false;
    }

    const bool sent = send_frame(Frame{
        .type = FrameType::tcp_data,
        .channel_id = tcp_channel_id_,
        .payload = std::move(payload),
    });
    if (sent && batch_timing_) {
        const auto finished = std::chrono::steady_clock::now();
        const auto batch_wait = std::chrono::duration_cast<std::chrono::microseconds>(
            finished - batch_timing_->started);
        std::scoped_lock lock{latency_mutex_};
        if (batch_timing_->epoch == latency_epoch_.load(std::memory_order_relaxed)) {
            tcp_latency_samples_.batch_wait.add(batch_wait);
            tcp_latency_samples_.steam_submit.add(
                std::chrono::duration_cast<std::chrono::microseconds>(finished - started));
            tcp_latency_samples_.bytes_sent += payload_size;
        }
    }
    return sent;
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
    if (notify_remote && tcp_channel_id_ != 0U) {
        static_cast<void>(send_frame(TunnelProtocol::make_tcp_close(
            tcp_channel_id_, CloseMessage{.code = code, .message = reason})));
    }
    clear_stream_resources();
    if (state_ != SessionState::stopped) {
        update_observable_state(reason);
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
    read_pause_timing_.reset();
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
    batch_timing_.reset();
    tcp_write_queue_.clear();
    tcp_write_queue_bytes_ = 0U;
    tcp_channel_id_ = 0U;
    tcp_active_ = false;
    tcp_slot_claimed_ = false;
}

void TunnelSession::terminate(const std::string& reason, const bool request_transport_close) {
    if (state_ == SessionState::stopped) {
        return;
    }
    clear_stream_resources();
    if (host_udp_forwarder_) {
        host_udp_forwarder_->stop();
        host_udp_forwarder_.reset();
    }
    udp_active_ = false;
    udp_preparing_ = false;
    std::error_code ignored;
    health_timer_.cancel(ignored);
    update_state(SessionState::stopped, reason);
    if (request_transport_close) {
        close_transport_handler_(transport_close_reason, reason);
    }
}

void TunnelSession::update_state(const SessionState state, const std::string_view reason,
                                 const SessionEventKind event_kind) {
    state_ = state;
    if (state_handler_) {
        state_handler_(state, event_kind, reason);
    }
}

void TunnelSession::update_observable_state(const std::string_view reason,
                                            const SessionEventKind event_kind) {
    if (state_ == SessionState::stopped) {
        return;
    }
    if (!peer_ready_ || (tcp_channel_id_ != 0U && !tcp_active_)) {
        update_state(SessionState::handshaking, reason, event_kind);
    } else if (tcp_active_ || udp_active_) {
        update_state(SessionState::active, reason, event_kind);
    } else {
        update_state(SessionState::waiting, reason, event_kind);
    }
}

} // namespace steam_tunnel
