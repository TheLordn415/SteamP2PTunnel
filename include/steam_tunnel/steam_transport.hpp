#pragma once

#include <steam/isteamnetworkingsockets.h>
#include <steam/steam_api.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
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
    int end_reason{};
    std::string debug_message;
};

/** @brief Owned copy of one reliable SteamNetworkingSockets message. */
struct TransportMessage {
    HSteamNetConnection connection{k_HSteamNetConnection_Invalid};
    std::uint64_t remote_steam_id{};
    std::vector<std::byte> data;
};

/** @brief Owns a P2P listener, connections, poll group, and reliable message I/O. */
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

    /** @brief Creates the Host P2P listener on the configured virtual port. */
    void start_listener(std::uint16_t virtual_port);

    /** @brief Starts a P2P connection to a Lobby owner. */
    [[nodiscard]] HSteamNetConnection connect(std::uint64_t remote_steam_id,
                                              std::uint16_t virtual_port);

    /** @brief Sends one reliable ordered message. */
    void send(HSteamNetConnection connection, std::span<const std::byte> data) const;

    /** @brief Drains up to max_messages messages from the shared poll group. */
    [[nodiscard]] std::vector<TransportMessage> receive_messages(std::size_t max_messages = 32);

    /** @brief Returns the current reliable Steam send queue size. */
    [[nodiscard]] std::size_t pending_reliable_bytes(HSteamNetConnection connection) const;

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

  private:
    struct ConnectionRecord {
        std::uint64_t remote_steam_id{};
        bool inbound{};
    };

    void on_connection_status_changed(SteamNetConnectionStatusChangedCallback_t* event);
    void ensure_poll_group();
    void emit_event(TransportEvent event) const;

    ISteamNetworkingSockets* sockets_{};
    HSteamListenSocket listener_{k_HSteamListenSocket_Invalid};
    HSteamNetPollGroup poll_group_{k_HSteamNetPollGroup_Invalid};
    mutable std::mutex mutex_;
    std::unordered_map<HSteamNetConnection, ConnectionRecord> connections_;
    AuthorizationHandler authorization_handler_;
    EventHandler event_handler_;
    CCallbackManual<SteamTransport, SteamNetConnectionStatusChangedCallback_t> connection_callback_;
};

} // namespace steam_tunnel
