#pragma once

#include "steam_tunnel/config.hpp"
#include "steam_tunnel/delivery.hpp"

#include <steam/isteamnetworkingsockets.h>
#include <steam/steam_api.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace steam_tunnel {

/** @brief Reports SteamNetworkingSockets transport failures. */
class SteamTransportError final : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

/** @brief Connection lifecycle event emitted by SteamTransport. */
struct TransportEvent {
    enum class Type {
        connecting,
        connected,
        disconnected,
    };

    Type type{};
    HSteamNetConnection connection{k_HSteamNetConnection_Invalid};
    std::uint64_t remote_steam_id{};
    ESteamNetworkingConnectionState old_state{k_ESteamNetworkingConnectionState_None};
    ESteamNetworkingConnectionState state{k_ESteamNetworkingConnectionState_None};
    int end_reason{};
    std::string debug_message;
    std::string relay_pop;
    std::string remote_pop;
    std::string detailed_status;
};

/** @brief One directly reachable Steam Datagram Relay point of presence. */
struct RelayPopCandidate {
    SteamNetworkingPOPID id{};
    std::string code;
    int direct_ping_ms{};
};

/** @brief Snapshot of Steam Datagram Relay initialization and reachability. */
struct RelayNetworkStatus {
    ESteamNetworkingAvailability availability{k_ESteamNetworkingAvailability_Unknown};
    ESteamNetworkingAvailability network_config{k_ESteamNetworkingAvailability_Unknown};
    ESteamNetworkingAvailability any_relay{k_ESteamNetworkingAvailability_Unknown};
    bool ping_measurement_in_progress{};
    std::string debug_message;
};

/** @brief Snapshot of real-time delivery metrics for one established connection. */
struct ConnectionStatistics {
    ESteamNetworkingConnectionState state{k_ESteamNetworkingConnectionState_None};
    std::optional<int> ping_ms;
    std::optional<float> local_connection_quality;
    std::optional<float> remote_connection_quality;
    std::size_t pending_reliable_bytes{};
    std::size_t pending_unreliable_bytes{};
    std::size_t sent_unacknowledged_reliable_bytes{};
    float outgoing_bytes_per_second{};
    float incoming_bytes_per_second{};
    int send_rate_bytes_per_second{};
    std::optional<std::chrono::microseconds> send_queue_time;
    std::optional<std::chrono::microseconds> udp_send_queue_time;
    bool dedicated_udp_lane{};
    std::string relay_pop;
    std::string remote_pop;
    std::string_view route{"unknown"};
};

[[nodiscard]] std::string_view
steam_connection_state_name(ESteamNetworkingConnectionState state) noexcept;
[[nodiscard]] std::string_view steam_connection_end_name(int reason) noexcept;
[[nodiscard]] std::string_view
steam_networking_availability_name(ESteamNetworkingAvailability availability) noexcept;
[[nodiscard]] int steam_send_flags(DeliveryMode mode) noexcept;
[[nodiscard]] std::optional<SendOutcome> classify_steam_send_result(DeliveryMode mode,
                                                                    EResult result) noexcept;
[[nodiscard]] SendQueueStatus steam_send_queue_status(
    const SteamNetConnectionRealTimeStatus_t& connection,
    const std::optional<std::array<SteamNetConnectionRealTimeLaneStatus_t, 2>>& lanes,
    DeliveryMode mode) noexcept;

/** @brief Owned copy of one SteamNetworkingSockets message. */
struct TransportMessage {
    HSteamNetConnection connection{k_HSteamNetConnection_Invalid};
    std::uint64_t remote_steam_id{};
    std::vector<std::byte> data;
    std::optional<TransportReceiveTiming> timing;
};

/** @brief One poll result and optional timestamps bracketing the Steam API call. */
struct TransportReceiveBatch {
    std::vector<TransportMessage> messages;
    std::size_t sdk_message_count{};
    std::optional<std::chrono::steady_clock::time_point> started_at;
    std::optional<std::chrono::steady_clock::time_point> finished_at;
    std::optional<std::chrono::microseconds> clock_sample;
};

/** @brief Owns a P2P listener, connections, poll group, and message I/O. */
class SteamTransport final {
  public:
    using AuthorizationHandler = std::function<bool(std::uint64_t)>;
    using EventHandler = std::function<void(const TransportEvent&)>;

    SteamTransport();
    ~SteamTransport();

    SteamTransport(const SteamTransport&) = delete;
    SteamTransport& operator=(const SteamTransport&) = delete;
    SteamTransport(SteamTransport&&) = delete;
    SteamTransport& operator=(SteamTransport&&) = delete;

    /** @brief Configures the data budget before creating listeners or connections. */
    void set_queue_limit(std::size_t bytes);

    /** @brief Creates the Host P2P listener on the configured virtual port. */
    void start_listener(std::uint16_t virtual_port, ConnectionType type);

    /** @brief Starts a P2P connection to a Lobby owner. */
    [[nodiscard]] HSteamNetConnection connect(std::uint64_t remote_steam_id,
                                              std::uint16_t virtual_port, ConnectionType type);

    /** @brief Configures the separate send lane before starting a combined peer session. */
    [[nodiscard]] EResult enable_udp_send_lane(HSteamNetConnection connection);

    /** @brief Makes incoming messages visible after the application starts the peer session. */
    [[nodiscard]] bool enable_receive(HSteamNetConnection connection) const;

    /** @brief Sends one message with the requested delivery guarantees. */
    [[nodiscard]] SendOutcome send(HSteamNetConnection connection, std::span<const std::byte> data,
                                   DeliveryMode mode = DeliveryMode::reliable) const;

    /** @brief Drains up to max_messages from the poll group. Join the reader before shutdown. */
    [[nodiscard]] TransportReceiveBatch receive_messages(std::size_t max_messages = 32,
                                                         bool measure_latency = false);

    /** @brief Returns Steam send queue occupancy, pacing rate, and estimated wait. */
    [[nodiscard]] SendQueueStatus send_queue_status(HSteamNetConnection connection,
                                                     DeliveryMode mode) const;

    /** @brief Returns current delivery metrics, or nullopt for an unknown connection. */
    [[nodiscard]] std::optional<ConnectionStatistics>
    connection_statistics(HSteamNetConnection connection) const;

    /** @brief Closes and forgets one connection. */
    void close_connection(HSteamNetConnection connection,
                          int reason = k_ESteamNetConnectionEnd_App_Generic,
                          std::string debug_message = "Application closed the connection") noexcept;

    /** @brief Closes all connections and transport handles. */
    void shutdown() noexcept;

    /** @brief Installs the authorization predicate for inbound P2P requests. */
    void set_authorization_handler(AuthorizationHandler handler);

    /** @brief Installs the connection lifecycle event handler. */
    void set_event_handler(EventHandler handler);

    /** @brief Returns the remote SteamID associated with a known connection. */
    [[nodiscard]] std::optional<std::uint64_t> remote_id(HSteamNetConnection connection) const;

    /** @brief Returns the number of tracked inbound and outbound connections. */
    [[nodiscard]] std::size_t connection_count() const;

    /** @brief Requests relay initialization and a fresh POP latency measurement if needed. */
    void prepare_relay_pop_discovery() const;

    /** @brief Returns current Steam Datagram Relay readiness details. */
    [[nodiscard]] RelayNetworkStatus relay_network_status() const;

    /** @brief Returns directly reachable relay POPs sorted by increasing ping. */
    [[nodiscard]] std::vector<RelayPopCandidate> ranked_relay_pops() const;

    /** @brief Restricts subsequent SDR connections to one relay cluster. */
    void force_relay_cluster(std::string_view pop_code) const;

  private:
    struct ConnectionRecord {
        std::uint64_t remote_steam_id{};
        bool inbound{};
        bool dedicated_udp_lane{};
    };

    struct RealtimeStatus {
        SteamNetConnectionRealTimeStatus_t connection{};
        std::optional<std::array<SteamNetConnectionRealTimeLaneStatus_t, 2>> lanes;
    };

    [[nodiscard]] std::optional<RealtimeStatus>
    realtime_status(HSteamNetConnection connection) const;
    void on_connection_status_changed(SteamNetConnectionStatusChangedCallback_t* event);
    void ensure_poll_group();
    void emit_event(TransportEvent event) const;

    ISteamNetworkingSockets* sockets_{};
    ISteamNetworkingUtils* utils_{};
    std::size_t queue_limit_bytes_{4U * 1024U * 1024U};
    HSteamListenSocket listener_{k_HSteamListenSocket_Invalid};
    HSteamNetPollGroup poll_group_{k_HSteamNetPollGroup_Invalid};
    mutable std::mutex mutex_;
    std::unordered_map<HSteamNetConnection, ConnectionRecord> connections_;
    AuthorizationHandler authorization_handler_;
    EventHandler event_handler_;
    CCallbackManual<SteamTransport, SteamNetConnectionStatusChangedCallback_t> connection_callback_;
};

} // namespace steam_tunnel
