#include "steam_tunnel/steam_transport.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <utility>

namespace steam_tunnel {
namespace {

struct MessageReleaser {
    void operator()(SteamNetworkingMessage_t* message) const noexcept {
        if (message != nullptr) {
            message->Release();
        }
    }
};

using MessagePtr = std::unique_ptr<SteamNetworkingMessage_t, MessageReleaser>;

} // namespace

SteamTransport::SteamTransport() : sockets_{SteamNetworkingSockets()} {
    if (sockets_ == nullptr) {
        throw SteamTransportError("SteamNetworkingSockets is unavailable");
    }
    connection_callback_.Register(this, &SteamTransport::on_connection_status_changed);
}

SteamTransport::~SteamTransport() {
    connection_callback_.Unregister();
    shutdown();
}

void SteamTransport::start_listener(const std::uint16_t virtual_port) {
    if (listener_ != k_HSteamListenSocket_Invalid) {
        throw SteamTransportError("P2P listener is already active");
    }
    ensure_poll_group();
    listener_ = sockets_->CreateListenSocketP2P(static_cast<int>(virtual_port), 0, nullptr);
    if (listener_ == k_HSteamListenSocket_Invalid) {
        throw SteamTransportError("Failed to create the P2P listener");
    }
}

HSteamNetConnection SteamTransport::connect(const std::uint64_t remote_steam_id,
                                            const std::uint16_t virtual_port) {
    if (remote_steam_id == 0U) {
        throw SteamTransportError("Remote SteamID must be nonzero");
    }
    ensure_poll_group();

    SteamNetworkingIdentity identity;
    identity.Clear();
    identity.SetSteamID64(remote_steam_id);
    const HSteamNetConnection connection =
        sockets_->ConnectP2P(identity, static_cast<int>(virtual_port), 0, nullptr);
    if (connection == k_HSteamNetConnection_Invalid) {
        throw SteamTransportError("Failed to start the P2P connection");
    }
    if (!sockets_->SetConnectionPollGroup(connection, poll_group_)) {
        sockets_->CloseConnection(connection, k_ESteamNetConnectionEnd_AppException_Generic,
                                  "Failed to assign the P2P poll group", false);
        throw SteamTransportError("Failed to assign the P2P connection to its poll group");
    }

    {
        std::scoped_lock lock{mutex_};
        connections_.emplace(
            connection, ConnectionRecord{.remote_steam_id = remote_steam_id, .inbound = false});
    }
    return connection;
}

void SteamTransport::send(const HSteamNetConnection connection,
                          const std::span<const std::byte> data) const {
    if (data.empty() || data.size() > std::numeric_limits<std::uint32_t>::max()) {
        throw SteamTransportError("Outgoing Steam message size is invalid");
    }
    {
        std::scoped_lock lock{mutex_};
        if (!connections_.contains(connection)) {
            throw SteamTransportError("Cannot send through an unknown P2P connection");
        }
    }

    const EResult result = sockets_->SendMessageToConnection(
        connection, data.data(), static_cast<std::uint32_t>(data.size()),
        k_nSteamNetworkingSend_Reliable, nullptr);
    if (result != k_EResultOK) {
        throw SteamTransportError("Steam failed to queue a reliable message");
    }
}

std::vector<TransportMessage> SteamTransport::receive_messages(const std::size_t max_messages) {
    if (poll_group_ == k_HSteamNetPollGroup_Invalid || max_messages == 0U) {
        return {};
    }
    constexpr std::size_t batch_limit = 64U;
    const std::size_t requested = std::min(max_messages, batch_limit);
    std::array<SteamNetworkingMessage_t*, batch_limit> messages{};
    const int count = sockets_->ReceiveMessagesOnPollGroup(poll_group_, messages.data(),
                                                           static_cast<int>(requested));
    if (count < 0) {
        throw SteamTransportError("Steam failed to receive P2P messages");
    }

    std::array<MessagePtr, batch_limit> owned_messages;
    for (int index = 0; index < count; ++index) {
        owned_messages[static_cast<std::size_t>(index)].reset(
            messages[static_cast<std::size_t>(index)]);
    }

    std::vector<TransportMessage> result;
    result.reserve(static_cast<std::size_t>(count));
    for (int index = 0; index < count; ++index) {
        const MessagePtr& message = owned_messages[static_cast<std::size_t>(index)];
        if (!message || message->m_cbSize <= 0 || message->m_pData == nullptr) {
            continue;
        }

        const std::optional<std::uint64_t> steam_id = remote_id(message->m_conn);
        if (!steam_id) {
            continue;
        }
        const auto* begin = static_cast<const std::byte*>(message->m_pData);
        result.push_back(TransportMessage{
            .connection = message->m_conn,
            .remote_steam_id = *steam_id,
            .data = std::vector<std::byte>{begin, begin + message->m_cbSize},
        });
    }
    return result;
}

std::size_t SteamTransport::pending_reliable_bytes(const HSteamNetConnection connection) const {
    SteamNetConnectionRealTimeStatus_t status{};
    if (sockets_->GetConnectionRealTimeStatus(connection, &status, 0, nullptr) != k_EResultOK ||
        status.m_cbPendingReliable <= 0) {
        return 0U;
    }
    return static_cast<std::size_t>(status.m_cbPendingReliable);
}

void SteamTransport::close_connection(const HSteamNetConnection connection, const int reason,
                                      std::string debug_message) noexcept {
    {
        std::scoped_lock lock{mutex_};
        connections_.erase(connection);
    }
    if (sockets_ != nullptr && connection != k_HSteamNetConnection_Invalid) {
        sockets_->CloseConnection(connection, reason, debug_message.c_str(), false);
    }
}

void SteamTransport::shutdown() noexcept {
    std::vector<HSteamNetConnection> connections;
    {
        std::scoped_lock lock{mutex_};
        connections.reserve(connections_.size());
        for (const auto& [connection, record] : connections_) {
            static_cast<void>(record);
            connections.push_back(connection);
        }
        connections_.clear();
    }
    for (const HSteamNetConnection connection : connections) {
        sockets_->CloseConnection(connection, k_ESteamNetConnectionEnd_App_Generic,
                                  "Transport shutdown", false);
    }
    if (listener_ != k_HSteamListenSocket_Invalid) {
        sockets_->CloseListenSocket(listener_);
        listener_ = k_HSteamListenSocket_Invalid;
    }
    if (poll_group_ != k_HSteamNetPollGroup_Invalid) {
        sockets_->DestroyPollGroup(poll_group_);
        poll_group_ = k_HSteamNetPollGroup_Invalid;
    }
}

void SteamTransport::set_authorization_handler(AuthorizationHandler handler) {
    std::scoped_lock lock{mutex_};
    authorization_handler_ = std::move(handler);
}

void SteamTransport::set_event_handler(EventHandler handler) {
    std::scoped_lock lock{mutex_};
    event_handler_ = std::move(handler);
}

std::optional<std::uint64_t> SteamTransport::remote_id(const HSteamNetConnection connection) const {
    std::scoped_lock lock{mutex_};
    const auto iterator = connections_.find(connection);
    if (iterator == connections_.end()) {
        return std::nullopt;
    }
    return iterator->second.remote_steam_id;
}

std::size_t SteamTransport::connection_count() const {
    std::scoped_lock lock{mutex_};
    return connections_.size();
}

void SteamTransport::on_connection_status_changed(
    SteamNetConnectionStatusChangedCallback_t* event) {
    if (event == nullptr) {
        return;
    }

    const HSteamNetConnection connection = event->m_hConn;
    const std::uint64_t remote_steam_id = event->m_info.m_identityRemote.GetSteamID64();
    const bool inbound = event->m_info.m_hListenSocket != k_HSteamListenSocket_Invalid &&
                         event->m_info.m_hListenSocket == listener_;

    if (event->m_info.m_eState == k_ESteamNetworkingConnectionState_Connecting && inbound) {
        AuthorizationHandler authorize;
        {
            std::scoped_lock lock{mutex_};
            authorize = authorization_handler_;
        }
        if (remote_steam_id == 0U || !authorize || !authorize(remote_steam_id)) {
            sockets_->CloseConnection(connection, k_ESteamNetConnectionEnd_App_Generic,
                                      "SteamID is not authorized for this Lobby", false);
            return;
        }
        if (sockets_->AcceptConnection(connection) != k_EResultOK ||
            !sockets_->SetConnectionPollGroup(connection, poll_group_)) {
            sockets_->CloseConnection(connection, k_ESteamNetConnectionEnd_AppException_Generic,
                                      "Failed to accept the authorized P2P connection", false);
            return;
        }
        {
            std::scoped_lock lock{mutex_};
            connections_[connection] =
                ConnectionRecord{.remote_steam_id = remote_steam_id, .inbound = true};
        }
        emit_event(TransportEvent{
            .type = TransportEvent::Type::connecting,
            .connection = connection,
            .remote_steam_id = remote_steam_id,
        });
        return;
    }

    const std::optional<std::uint64_t> known_remote = remote_id(connection);
    if (!known_remote) {
        return;
    }
    if (event->m_info.m_eState == k_ESteamNetworkingConnectionState_Connected) {
        emit_event(TransportEvent{
            .type = TransportEvent::Type::connected,
            .connection = connection,
            .remote_steam_id = *known_remote,
        });
        return;
    }
    if (event->m_info.m_eState == k_ESteamNetworkingConnectionState_ClosedByPeer ||
        event->m_info.m_eState == k_ESteamNetworkingConnectionState_ProblemDetectedLocally) {
        const TransportEvent transport_event{
            .type = TransportEvent::Type::disconnected,
            .connection = connection,
            .remote_steam_id = *known_remote,
            .end_reason = event->m_info.m_eEndReason,
            .debug_message = event->m_info.m_szEndDebug,
        };
        close_connection(connection, event->m_info.m_eEndReason, event->m_info.m_szEndDebug);
        emit_event(transport_event);
    }
}

void SteamTransport::ensure_poll_group() {
    if (poll_group_ != k_HSteamNetPollGroup_Invalid) {
        return;
    }
    poll_group_ = sockets_->CreatePollGroup();
    if (poll_group_ == k_HSteamNetPollGroup_Invalid) {
        throw SteamTransportError("Failed to create the P2P poll group");
    }
}

void SteamTransport::emit_event(TransportEvent event) const {
    EventHandler handler;
    {
        std::scoped_lock lock{mutex_};
        handler = event_handler_;
    }
    if (handler) {
        handler(event);
    }
}

} // namespace steam_tunnel
