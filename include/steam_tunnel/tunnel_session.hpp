#pragma once

#include "steam_tunnel/delivery.hpp"
#include "steam_tunnel/tcp_connector.hpp"
#include "steam_tunnel/tunnel_protocol.hpp"
#include "steam_tunnel/udp_forwarder.hpp"
#include "steam_tunnel/version.hpp"

#include <asio/io_context.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/steady_timer.hpp>
#include <asio/strand.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace steam_tunnel {

/** @brief Side-specific behavior of a tunnel session. */
enum class SessionRole {
    host,
    client,
};

/** @brief Observable lifecycle state of one peer tunnel. */
enum class SessionState {
    waiting,
    handshaking,
    active,
    stopped,
};

/** @brief Semantic category used to route one observable session event to a log level. */
enum class SessionEventKind : std::uint8_t {
    lifecycle,
    udp_to_steam,
    udp_to_local,
    udp_runtime_error,
};

/** @brief Observable state of one protocol-specific tunnel channel. */
enum class ChannelState {
    disabled,
    idle,
    opening,
    active,
    error,
};

[[nodiscard]] std::string_view channel_state_name(ChannelState state) noexcept;

/** @brief Immutable limits and peer identity used by one tunnel session. */
struct TunnelSessionOptions {
    SessionRole role{};
    std::uint64_t remote_steam_id{};
    SemanticVersion application_version{
        application_version_major, application_version_minor, application_version_patch};
    ConnectionType connection_type{ConnectionType::tcp};
    std::array<std::uint8_t, 16> session_nonce{};
    std::string target_host{"127.0.0.1"};
    std::uint16_t target_port{25565};
    std::chrono::seconds handshake_timeout{10};
    std::chrono::seconds idle_timeout{60};
    std::size_t queue_limit_bytes{4U * 1024U * 1024U};
};

/** @brief Snapshot of byte counters maintained by one tunnel session. */
struct TunnelSessionStatistics {
    std::uint64_t tcp_to_steam_bytes{};
    std::uint64_t steam_to_tcp_bytes{};
    std::uint64_t udp_to_steam_bytes{};
    std::uint64_t steam_to_udp_bytes{};
    std::uint64_t udp_to_steam_datagrams{};
    std::uint64_t steam_to_udp_datagrams{};
    std::uint64_t udp_dropped_datagrams{};
};

struct LatencySamples {
    std::size_t count{};
    std::chrono::microseconds peak{};
    std::chrono::microseconds total{};

    void add(std::chrono::microseconds elapsed) noexcept {
        ++count;
        peak = std::max(peak, elapsed);
        total += elapsed;
    }
};

/** @brief Per-interval local TCP timing samples. All clocks are local to this process. */
struct TcpLatencySamples {
    LatencySamples batch_wait;
    LatencySamples steam_submit;
    LatencySamples steam_receive_wait;
    std::optional<ReceivePollContext> receive_peak_poll;
    std::chrono::steady_clock::time_point receive_peak_at{};
    LatencySamples poll_to_dispatch;
    LatencySamples dispatch_to_write_queue;
    LatencySamples tcp_write_queue_wait;
    LatencySamples poll_to_tcp_write;
    LatencySamples tcp_write;
    LatencySamples steam_to_tcp;
    LatencySamples read_pause_age;
    LatencySamples read_retry_late;
    LatencySamples batch_timer_late;
    std::size_t read_pause_starts{};
    std::size_t read_delay_checks{};
    std::size_t read_byte_checks{};
    std::size_t read_budget_checks{};
    std::size_t steam_receive_over_20ms{};
    std::size_t steam_receive_over_50ms{};
    std::size_t steam_receive_over_100ms{};
    std::size_t write_queue_peak_bytes{};
    std::size_t write_queue_peak_frames{};
    std::size_t bytes_sent{};
    std::size_t bytes_written{};
};

/** @brief Per-interval UDP delivery timings and peer-local drop reasons. */
struct UdpLatencySamples {
    LatencySamples local_to_steam;
    LatencySamples steam_submit;
    LatencySamples steam_receive_wait;
    std::optional<ReceivePollContext> receive_peak_poll;
    std::chrono::steady_clock::time_point receive_peak_at{};
    LatencySamples poll_to_dispatch;
    LatencySamples dispatch_to_forwarder;
    LatencySamples write_queue_wait;
    LatencySamples socket_write;
    LatencySamples steam_to_socket;
    std::array<std::size_t, static_cast<std::size_t>(UdpDropReason::count)> drops{};
    std::size_t steam_receive_over_20ms{};
    std::size_t steam_receive_over_50ms{};
    std::size_t steam_receive_over_100ms{};
    std::size_t rx_datagrams{};
    std::size_t tx_datagrams{};
    std::size_t rx_bytes{};
    std::size_t tx_bytes{};
    std::size_t write_queue_depth_peak{};
};

/** @brief Bridges one Steam P2P peer with its enabled TCP and UDP channels. */
class TunnelSession final : public std::enable_shared_from_this<TunnelSession> {
  public:
    using SendHandler = std::function<SendOutcome(std::span<const std::byte>, DeliveryMode)>;
    using SendQueueHandler = std::function<SendQueueStatus(DeliveryMode)>;
    using CloseTransportHandler = std::function<void(int, std::string)>;
    using StateHandler = std::function<void(SessionState, SessionEventKind, std::string_view)>;
    using ReadyHandler = std::function<void()>;
    using UdpDeliveryHandler = std::function<std::optional<UdpDropReason>(
        std::span<const std::byte>, UdpForwarder::WriteTimingHandler)>;

    /**
     * @brief Constructs an inactive session with non-owning transport callbacks.
     * @note Transport callbacks must remain valid until stop or transport_disconnected is called.
     */
    TunnelSession(asio::io_context& io_context, TunnelSessionOptions options,
                  SendHandler send_handler, SendQueueHandler send_queue_handler,
                  CloseTransportHandler close_transport_handler, StateHandler state_handler = {},
                  ReadyHandler ready_handler = {}, UdpDeliveryHandler udp_delivery_handler = {});

    /** @brief Starts connection-level heartbeat and idle detection. */
    void start();

    /**
     * @brief Attaches a newly accepted local TCP socket in Client mode.
     * @return false when another stream is active or the session is not a Client session.
     */
    [[nodiscard]] bool try_attach_client_socket(asio::ip::tcp::socket socket);

    /** @brief Queues one complete local or target UDP datagram for Steam delivery. */
    void receive_local_udp_datagram(std::span<const std::byte> datagram);

    /** @brief Accounts for a datagram dropped by an owned local UDP socket. */
    void record_udp_drop(UdpDropReason reason);

    /** @brief Queues one complete Steam wire message for validation and processing. */
    void receive_wire_message(std::span<const std::byte> wire_message,
                              std::optional<TransportReceiveTiming> timing = std::nullopt);
    /** @brief Transfers ownership of a received frame to the session strand. */
    void receive_owned_wire_message(std::vector<std::byte> wire_message,
                                    std::optional<TransportReceiveTiming> timing);

    /** @brief Starts or stops timing the current session without changing the tunnel. */
    void set_latency_diagnostics(bool enabled);

    /** @brief Takes and clears the local TCP timing samples collected so far. */
    [[nodiscard]] TcpLatencySamples take_tcp_latency_samples();
    /** @brief Extracts and resets the UDP timing and drop counters for the current interval. */
    [[nodiscard]] UdpLatencySamples take_udp_latency_samples();

    /** @brief Stops the session after its Steam connection disappeared. */
    void transport_disconnected(std::string reason);

    /** @brief Stops timers and TCP resources without requesting another transport close. */
    void stop();

    /** @brief Returns the latest lock-free session state snapshot. */
    [[nodiscard]] SessionState state() const noexcept;

    [[nodiscard]] ChannelState tcp_state() const noexcept;
    [[nodiscard]] ChannelState udp_state() const noexcept;

    /** @brief Returns the remote SteamID represented by this session. */
    [[nodiscard]] std::uint64_t remote_steam_id() const noexcept;

    /** @brief Returns lock-free traffic counter snapshots. */
    [[nodiscard]] TunnelSessionStatistics statistics() const noexcept;

  private:
    struct IncomingTiming {
        TransportReceiveTiming transport;
        std::uint64_t epoch;
        std::chrono::steady_clock::time_point dispatched_at;
    };
    struct TcpWrite {
        std::vector<std::byte> data;
        std::optional<IncomingTiming> timing;
        std::chrono::steady_clock::time_point queued_at;
    };
    struct BatchTiming {
        std::chrono::steady_clock::time_point started;
        std::uint64_t epoch;
    };

    void handle_wire_message(std::vector<std::byte> wire_message,
                             const std::optional<IncomingTiming>& timing);
    void handle_frame(Frame frame, const std::optional<IncomingTiming>& timing);
    void handle_session_open(const Frame& frame);
    void handle_session_open_response(const Frame& frame);
    void handle_tcp_open(const Frame& frame);
    void handle_tcp_open_response(const Frame& frame);
    void handle_tcp_data(Frame frame, const std::optional<IncomingTiming>& timing);
    void handle_tcp_close(const Frame& frame);
    void handle_udp_datagram(Frame frame, const std::optional<IncomingTiming>& timing);
    void handle_error(const Frame& frame);

    void begin_host_backend_connect(std::uint32_t channel_id);
    void begin_host_udp_prepare();
    void complete_host_session_open(const std::error_code& error);
    void begin_tcp_read();
    void schedule_backpressure_check();
    void on_tcp_read(const std::error_code& error, std::size_t transferred);
    void append_tcp_data(std::span<const std::byte> data);
    void flush_aggregate();
    void enqueue_tcp_write(std::vector<std::byte> data, const std::optional<IncomingTiming>& timing);
    void begin_tcp_write();
    void record_tcp_write(const TcpWrite& write, std::chrono::steady_clock::time_point started);
    void record_timer_lateness(LatencySamples TcpLatencySamples::* samples,
                               const BatchTiming& timer);

    void start_handshake_timeout();
    void start_health_check();
    void schedule_health_check();
    [[nodiscard]] bool send_frame(const Frame& frame);
    void send_udp_datagram(std::vector<std::byte> datagram, std::optional<BatchTiming> timing);
    void record_udp_write(const IncomingTiming& timing,
                          std::chrono::steady_clock::time_point queued_at,
                          std::chrono::steady_clock::time_point started,
                          std::chrono::steady_clock::time_point finished, std::size_t outstanding);
    [[nodiscard]] bool send_data(std::vector<std::byte> payload);
    void protocol_violation(const std::string& reason);
    void close_stream(std::uint16_t code, const std::string& reason, bool notify_remote);
    void clear_stream_resources();
    void terminate(const std::string& reason, bool request_transport_close);
    void update_state(SessionState state, std::string_view reason,
                      SessionEventKind event_kind = SessionEventKind::lifecycle);
    void update_observable_state(std::string_view reason,
                                 SessionEventKind event_kind = SessionEventKind::lifecycle);

    asio::io_context& io_context_;
    asio::strand<asio::io_context::executor_type> strand_;
    TunnelSessionOptions options_;
    SendHandler send_handler_;
    SendQueueHandler send_queue_handler_;
    CloseTransportHandler close_transport_handler_;
    StateHandler state_handler_;
    ReadyHandler ready_handler_;
    UdpDeliveryHandler udp_delivery_handler_;

    std::optional<asio::ip::tcp::socket> tcp_socket_;
    std::shared_ptr<TcpConnector> connector_;
    std::shared_ptr<UdpForwarder> host_udp_forwarder_;
    asio::steady_timer handshake_timer_;
    asio::steady_timer health_timer_;
    asio::steady_timer aggregation_timer_;
    asio::steady_timer backpressure_timer_;

    std::array<std::byte, TunnelProtocol::max_tcp_data_payload_size> read_buffer_{};
    std::vector<std::byte> aggregate_buffer_;
    std::optional<BatchTiming> batch_timing_;
    std::optional<BatchTiming> read_pause_timing_;
    std::deque<std::shared_ptr<TcpWrite>> tcp_write_queue_;
    std::size_t tcp_write_queue_bytes_{};
    // Odd epochs collect diagnostics. Toggling invalidates samples from in-flight operations.
    std::atomic_uint64_t latency_epoch_{};
    std::mutex latency_mutex_;
    TcpLatencySamples tcp_latency_samples_;
    UdpLatencySamples udp_latency_samples_;
    std::uint32_t tcp_channel_id_{};
    std::uint32_t next_tcp_channel_id_{1};
    std::uint64_t next_ping_token_{1};
    bool read_in_progress_{};
    bool read_paused_{};
    bool write_in_progress_{};
    bool aggregation_timer_active_{};
    std::atomic_bool peer_ready_{};
    std::atomic_bool tcp_active_{};
    std::atomic_bool udp_active_{};
    std::atomic_bool udp_preparing_{};
    std::atomic_bool udp_error_{};
    std::atomic_bool started_{};
    std::atomic_bool tcp_slot_claimed_{};
    std::atomic<SessionState> state_{SessionState::waiting};
    std::chrono::steady_clock::time_point last_incoming_activity_;
    std::chrono::steady_clock::time_point last_ping_sent_;
    std::atomic_uint64_t tcp_to_steam_bytes_{};
    std::atomic_uint64_t steam_to_tcp_bytes_{};
    std::atomic_uint64_t udp_to_steam_bytes_{};
    std::atomic_uint64_t steam_to_udp_bytes_{};
    std::atomic_uint64_t udp_to_steam_datagrams_{};
    std::atomic_uint64_t steam_to_udp_datagrams_{};
    std::atomic_uint64_t udp_dropped_datagrams_{};
};

} // namespace steam_tunnel
