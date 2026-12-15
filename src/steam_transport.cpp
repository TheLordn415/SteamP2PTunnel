#include "steam_tunnel/steam_transport.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>

namespace steam_tunnel {
namespace {

constexpr std::uint16_t reliable_lane = 0;
constexpr std::uint16_t udp_lane = 1;
constexpr std::array lane_weights{std::uint16_t{1}, std::uint16_t{4}};
constexpr std::size_t control_reserve = 64U * 1024U;

struct MessageReleaser {
    void operator()(SteamNetworkingMessage_t* message) const noexcept {
        if (message != nullptr) {
            message->Release();
        }
    }
};

using MessagePtr = std::unique_ptr<SteamNetworkingMessage_t, MessageReleaser>;

std::size_t nonnegative_size(const int value) noexcept {
    return value > 0 ? static_cast<std::size_t>(value) : 0U;
}

std::optional<std::chrono::microseconds> send_queue_wait(
    const SteamNetworkingMicroseconds wait) noexcept {
    if (wait < 0 || wait == std::numeric_limits<SteamNetworkingMicroseconds>::max()) {
        return std::nullopt;
    }
    return std::chrono::microseconds{wait};
}

SteamNetworkingConfigValue_t send_buffer_config(const std::size_t queue_limit,
                                                 const ConnectionType type) {
    const auto udp_reserve = type == ConnectionType::both ? udp_lane_queue_limit(queue_limit) : 0U;
    SteamNetworkingConfigValue_t buffer;
    buffer.SetInt32(k_ESteamNetworkingConfig_SendBufferSize,
                    static_cast<std::int32_t>(queue_limit + udp_reserve + control_reserve));
    return buffer;
}

std::string render_pop(const SteamNetworkingPOPID pop) {
    return pop == 0U ? std::string{} : std::string{SteamNetworkingPOPIDRender{pop}.c_str()};
}

std::string detailed_connection_status(ISteamNetworkingSockets* sockets,
                                       const HSteamNetConnection connection) {
    constexpr std::size_t buffer_size = 4096U;
    std::array<char, buffer_size> buffer{};
    if (sockets->GetDetailedConnectionStatus(connection, buffer.data(),
                                             static_cast<int>(buffer.size())) < 0) {
        return {};
    }
    buffer.back() = '\0';
    return buffer.data();
}

} // namespace

std::string_view steam_connection_state_name(const ESteamNetworkingConnectionState state) noexcept {
    switch (state) {
    case k_ESteamNetworkingConnectionState_None:
        return "None";
    case k_ESteamNetworkingConnectionState_Connecting:
        return "Connecting";
    case k_ESteamNetworkingConnectionState_FindingRoute:
        return "FindingRoute";
    case k_ESteamNetworkingConnectionState_Connected:
        return "Connected";
    case k_ESteamNetworkingConnectionState_ClosedByPeer:
        return "ClosedByPeer";
    case k_ESteamNetworkingConnectionState_ProblemDetectedLocally:
        return "ProblemDetectedLocally";
    case k_ESteamNetworkingConnectionState_FinWait:
        return "FinWait";
    case k_ESteamNetworkingConnectionState_Linger:
        return "Linger";
    case k_ESteamNetworkingConnectionState_Dead:
        return "Dead";
    default:
        return "Unknown";
    }
}

std::string_view steam_connection_end_name(const int reason) noexcept {
    switch (reason) {
    case k_ESteamNetConnectionEnd_Invalid:
        return "Invalid";
    case k_ESteamNetConnectionEnd_App_Generic:
        return "App_Generic";
    case k_ESteamNetConnectionEnd_AppException_Generic:
        return "AppException_Generic";
    case k_ESteamNetConnectionEnd_Local_OfflineMode:
        return "Local_OfflineMode";
    case k_ESteamNetConnectionEnd_Local_ManyRelayConnectivity:
        return "Local_ManyRelayConnectivity";
    case k_ESteamNetConnectionEnd_Local_HostedServerPrimaryRelay:
        return "Local_HostedServerPrimaryRelay";
    case k_ESteamNetConnectionEnd_Local_NetworkConfig:
        return "Local_NetworkConfig";
    case k_ESteamNetConnectionEnd_Local_Rights:
        return "Local_Rights";
    case k_ESteamNetConnectionEnd_Local_P2P_ICE_NoPublicAddresses:
        return "Local_P2P_ICE_NoPublicAddresses";
    case k_ESteamNetConnectionEnd_Remote_Timeout:
        return "Remote_Timeout";
    case k_ESteamNetConnectionEnd_Remote_BadCrypt:
        return "Remote_BadCrypt";
    case k_ESteamNetConnectionEnd_Remote_BadCert:
        return "Remote_BadCert";
    case k_ESteamNetConnectionEnd_Remote_BadProtocolVersion:
        return "Remote_BadProtocolVersion";
    case k_ESteamNetConnectionEnd_Remote_P2P_ICE_NoPublicAddresses:
        return "Remote_P2P_ICE_NoPublicAddresses";
    case k_ESteamNetConnectionEnd_Misc_Generic:
        return "Misc_Generic";
    case k_ESteamNetConnectionEnd_Misc_InternalError:
        return "Misc_InternalError";
    case k_ESteamNetConnectionEnd_Misc_Timeout:
        return "Misc_Timeout";
    case k_ESteamNetConnectionEnd_Misc_SteamConnectivity:
        return "Misc_SteamConnectivity";
    case k_ESteamNetConnectionEnd_Misc_NoRelaySessionsToClient:
        return "Misc_NoRelaySessionsToClient";
    case k_ESteamNetConnectionEnd_Misc_P2P_Rendezvous:
        return "Misc_P2P_Rendezvous";
    case k_ESteamNetConnectionEnd_Misc_P2P_NAT_Firewall:
        return "Misc_P2P_NAT_Firewall";
    case k_ESteamNetConnectionEnd_Misc_PeerSentNoConnection:
        return "Misc_PeerSentNoConnection";
    default:
        if (reason >= k_ESteamNetConnectionEnd_App_Min &&
            reason <= k_ESteamNetConnectionEnd_App_Max) {
            return "App";
        }
        if (reason >= k_ESteamNetConnectionEnd_AppException_Min &&
            reason <= k_ESteamNetConnectionEnd_AppException_Max) {
            return "AppException";
        }
        if (reason >= k_ESteamNetConnectionEnd_Local_Min &&
            reason <= k_ESteamNetConnectionEnd_Local_Max) {
            return "Local";
        }
        if (reason >= k_ESteamNetConnectionEnd_Remote_Min &&
            reason <= k_ESteamNetConnectionEnd_Remote_Max) {
            return "Remote";
        }
        if (reason >= k_ESteamNetConnectionEnd_Misc_Min &&
            reason <= k_ESteamNetConnectionEnd_Misc_Max) {
            return "Misc";
        }
        return "Unknown";
    }
}

std::string_view
steam_networking_availability_name(const ESteamNetworkingAvailability availability) noexcept {
    switch (availability) {
    case k_ESteamNetworkingAvailability_CannotTry:
        return "CannotTry";
    case k_ESteamNetworkingAvailability_Failed:
        return "Failed";
    case k_ESteamNetworkingAvailability_Previously:
        return "Previously";
    case k_ESteamNetworkingAvailability_Retrying:
        return "Retrying";
    case k_ESteamNetworkingAvailability_NeverTried:
        return "NeverTried";
    case k_ESteamNetworkingAvailability_Waiting:
        return "Waiting";
    case k_ESteamNetworkingAvailability_Attempting:
        return "Attempting";
    case k_ESteamNetworkingAvailability_Current:
        return "Current";
    case k_ESteamNetworkingAvailability_Unknown:
        return "Unknown";
    default:
        return "Unknown";
    }
}

int steam_send_flags(const DeliveryMode mode) noexcept {
    // TCP data is already batched by TunnelSession. Avoid a second wait in Steam.
    return mode == DeliveryMode::reliable ? k_nSteamNetworkingSend_ReliableNoNagle
                                          : k_nSteamNetworkingSend_UnreliableNoDelay;
}

std::optional<SendOutcome> classify_steam_send_result(const DeliveryMode mode,
                                                      const EResult result) noexcept {
    if (result == k_EResultOK) {
        return SendOutcome::queued;
    }
    if (mode == DeliveryMode::unreliable_no_delay &&
        (result == k_EResultIgnored || result == k_EResultLimitExceeded)) {
        return SendOutcome::dropped;
    }
    return std::nullopt;
}

SteamTransport::SteamTransport()
    : sockets_{SteamNetworkingSockets()}, utils_{SteamNetworkingUtils()} {
    if (sockets_ == nullptr || utils_ == nullptr) {
        throw SteamTransportError("Steam networking interfaces are unavailable");
    }
    connection_callback_.Register(this, &SteamTransport::on_connection_status_changed);
}

SteamTransport::~SteamTransport() {
    connection_callback_.Unregister();
    shutdown();
}

void SteamTransport::set_queue_limit(const std::size_t bytes) {
    if (bytes < 32768U || bytes > 64U * 1024U * 1024U) {
        throw SteamTransportError("Invalid Steam send queue budget");
    }
    queue_limit_bytes_ = bytes;
}

void SteamTransport::start_listener(const std::uint16_t virtual_port, const ConnectionType type) {
    if (listener_ != k_HSteamListenSocket_Invalid) {
        throw SteamTransportError("P2P listener is already active");
    }
    ensure_poll_group();
    const auto buffer = send_buffer_config(queue_limit_bytes_, type);
    listener_ = sockets_->CreateListenSocketP2P(static_cast<int>(virtual_port), 1, &buffer);
    if (listener_ == k_HSteamListenSocket_Invalid) {
        throw SteamTransportError("Failed to create the P2P listener");
    }
}

HSteamNetConnection SteamTransport::connect(const std::uint64_t remote_steam_id,
                                            const std::uint16_t virtual_port,
                                            const ConnectionType type) {
    if (remote_steam_id == 0U) {
        throw SteamTransportError("Remote SteamID must be nonzero");
    }
    ensure_poll_group();

    SteamNetworkingIdentity identity;
    identity.Clear();
    identity.SetSteamID64(remote_steam_id);
    const auto buffer = send_buffer_config(queue_limit_bytes_, type);
    const HSteamNetConnection connection =
        sockets_->ConnectP2P(identity, static_cast<int>(virtual_port), 1, &buffer);
    if (connection == k_HSteamNetConnection_Invalid) {
        throw SteamTransportError("Failed to start the P2P connection");
    }
    {
        std::scoped_lock lock{mutex_};
        connections_.emplace(
            connection, ConnectionRecord{.remote_steam_id = remote_steam_id, .inbound = false});
    }
    return connection;
}

EResult SteamTransport::enable_udp_send_lane(const HSteamNetConnection connection) {
    std::scoped_lock lock{mutex_};
    const auto record = connections_.find(connection);
    if (record == connections_.end())
        return k_EResultNoConnection;
    if (record->second.dedicated_udp_lane)
        return k_EResultOK;

    // Share time at the same priority so saturated UDP cannot starve reliable control frames.
    const EResult result = sockets_->ConfigureConnectionLanes(
        connection, static_cast<int>(lane_weights.size()), nullptr, lane_weights.data());
    record->second.dedicated_udp_lane = result == k_EResultOK;
    return result;
}

bool SteamTransport::enable_receive(const HSteamNetConnection connection) const {
    return sockets_->SetConnectionPollGroup(connection, poll_group_);
}

SendOutcome SteamTransport::send(const HSteamNetConnection connection,
                                 const std::span<const std::byte> data,
                                 const DeliveryMode mode) const {
    if (data.empty() || data.size() > k_cbMaxSteamNetworkingSocketsMessageSizeSend) {
        throw SteamTransportError("Outgoing Steam message size is invalid");
    }
    bool dedicated_udp = false;
    {
        std::scoped_lock lock{mutex_};
        const auto record = connections_.find(connection);
        if (record == connections_.end()) {
            throw SteamTransportError("Cannot send through an unknown P2P connection");
        }
        dedicated_udp = record->second.dedicated_udp_lane && mode == DeliveryMode::unreliable_no_delay;
    }

    EResult result;
    if (dedicated_udp) {
        auto* message = utils_->AllocateMessage(static_cast<int>(data.size()));
        if (!message)
            return SendOutcome::dropped;
        std::memcpy(message->m_pData, data.data(), data.size());
        message->m_conn = connection;
        message->m_nFlags = steam_send_flags(mode);
        message->m_idxLane = udp_lane;
        int64 number{};
        // Steam owns the message even on rejection.
        sockets_->SendMessages(1, &message, &number, true);
        if (number > 0)
            return SendOutcome::queued;
        result = number < 0 ? static_cast<EResult>(-number) : k_EResultFail;
    } else {
        result = sockets_->SendMessageToConnection(
            connection, data.data(), static_cast<std::uint32_t>(data.size()), steam_send_flags(mode),
            nullptr);
    }
    if (const std::optional<SendOutcome> outcome = classify_steam_send_result(mode, result)) {
        return *outcome;
    }
    throw SteamTransportError("Steam failed to queue a message (EResult " +
                              std::to_string(static_cast<int>(result)) + ")");
}

TransportReceiveBatch SteamTransport::receive_messages(const std::size_t max_messages,
                                                       const bool measure_latency) {
    if (poll_group_ == k_HSteamNetPollGroup_Invalid || max_messages == 0U) {
        return {};
    }
    constexpr std::size_t batch_limit = 64U;
    const std::size_t requested = std::min(max_messages, batch_limit);
    std::array<SteamNetworkingMessage_t*, batch_limit> messages{};
    TransportReceiveBatch result;
    if (measure_latency)
        result.started_at = std::chrono::steady_clock::now();
    const int count = sockets_->ReceiveMessagesOnPollGroup(poll_group_, messages.data(),
                                                           static_cast<int>(requested));
    if (count < 0) {
        throw SteamTransportError("Steam failed to receive P2P messages");
    }
    if (measure_latency)
        result.finished_at = std::chrono::steady_clock::now();
    const bool timed = measure_latency && count > 0;
    const auto steam_now = timed ? utils_->GetLocalTimestamp() : 0;
    if (timed) {
        result.clock_sample = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - *result.finished_at);
    }
    result.sdk_message_count = static_cast<std::size_t>(count);

    std::array<MessagePtr, batch_limit> owned_messages;
    for (int index = 0; index < count; ++index) {
        owned_messages[static_cast<std::size_t>(index)].reset(
            messages[static_cast<std::size_t>(index)]);
    }

    result.messages.reserve(result.sdk_message_count);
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
        std::optional<TransportReceiveTiming> timing;
        if (timed) {
            timing.emplace(*result.finished_at);
            if (message->m_usecTimeReceived > 0 && message->m_usecTimeReceived <= steam_now) {
                timing->steam_receive_wait =
                    std::chrono::microseconds{steam_now - message->m_usecTimeReceived};
            }
        }
        result.messages.push_back(TransportMessage{
            .connection = message->m_conn,
            .remote_steam_id = *steam_id,
            .data = std::vector<std::byte>{begin, begin + message->m_cbSize},
            .timing = timing,
        });
    }
    return result;
}

SendQueueStatus steam_send_queue_status(
    const SteamNetConnectionRealTimeStatus_t& connection,
    const std::optional<std::array<SteamNetConnectionRealTimeLaneStatus_t, 2>>& lanes,
    const DeliveryMode mode) noexcept {
    const auto read_status = [&](const auto& status) -> SendQueueStatus {
        return {
            .pending_bytes = nonnegative_size(status.m_cbPendingReliable) +
                             nonnegative_size(status.m_cbPendingUnreliable),
            .unacked_bytes = nonnegative_size(status.m_cbSentUnackedReliable),
            .rate_bytes_per_second = std::max(connection.m_nSendRateBytesPerSecond, 0),
            .estimated_wait = send_queue_wait(status.m_usecQueueTime),
            .dedicated_udp_lane = lanes.has_value(),
        };
    };
    const auto lane = mode == DeliveryMode::unreliable_no_delay ? udp_lane : reliable_lane;
    return lanes ? read_status((*lanes)[lane]) : read_status(connection);
}

SendQueueStatus SteamTransport::send_queue_status(const HSteamNetConnection connection,
                                                   const DeliveryMode mode) const {
    const auto status = realtime_status(connection);
    return status ? steam_send_queue_status(status->connection, status->lanes, mode)
                  : SendQueueStatus{};
}

std::optional<SteamTransport::RealtimeStatus>
SteamTransport::realtime_status(const HSteamNetConnection connection) const {
    RealtimeStatus status;
    {
        std::scoped_lock lock{mutex_};
        const auto record = connections_.find(connection);
        if (record == connections_.end()) {
            return std::nullopt;
        }
        if (record->second.dedicated_udp_lane)
            status.lanes.emplace();
    }

    const auto result = sockets_->GetConnectionRealTimeStatus(
        connection, &status.connection, status.lanes ? static_cast<int>(status.lanes->size()) : 0,
        status.lanes ? status.lanes->data() : nullptr);
    if (result != k_EResultOK) {
        return std::nullopt;
    }
    return status;
}

std::optional<ConnectionStatistics>
SteamTransport::connection_statistics(const HSteamNetConnection connection) const {
    const auto realtime = realtime_status(connection);
    if (!realtime) {
        return std::nullopt;
    }
    const auto& status = realtime->connection;
    SteamNetConnectionInfo_t info{};
    const bool has_info = sockets_->GetConnectionInfo(connection, &info);
    std::string_view route = "unknown";
    if (has_info && info.m_idPOPRelay != 0U)
        route = "sdr";
    else if (has_info && (info.m_nFlags & k_nSteamNetworkConnectionInfoFlags_Relayed) != 0)
        route = "relayed";
    else if (has_info && !info.m_addrRemote.IsIPv6AllZeros())
        route = "direct";

    const auto known_quality = [](const float value) -> std::optional<float> {
        return value >= 0.0F ? std::optional<float>{value} : std::nullopt;
    };
    return ConnectionStatistics{
        .state = status.m_eState,
        .ping_ms = status.m_nPing > 0 ? std::optional<int>{status.m_nPing} : std::nullopt,
        .local_connection_quality = known_quality(status.m_flConnectionQualityLocal),
        .remote_connection_quality = known_quality(status.m_flConnectionQualityRemote),
        .pending_reliable_bytes = nonnegative_size(status.m_cbPendingReliable),
        .pending_unreliable_bytes = nonnegative_size(status.m_cbPendingUnreliable),
        .sent_unacknowledged_reliable_bytes = nonnegative_size(status.m_cbSentUnackedReliable),
        .outgoing_bytes_per_second = std::max(status.m_flOutBytesPerSec, 0.0F),
        .incoming_bytes_per_second = std::max(status.m_flInBytesPerSec, 0.0F),
        .send_rate_bytes_per_second = std::max(status.m_nSendRateBytesPerSecond, 0),
        .send_queue_time = steam_send_queue_status(status, realtime->lanes, DeliveryMode::reliable)
                               .estimated_wait,
        .udp_send_queue_time =
            steam_send_queue_status(status, realtime->lanes, DeliveryMode::unreliable_no_delay)
                .estimated_wait,
        .dedicated_udp_lane = realtime->lanes.has_value(),
        .relay_pop = has_info ? render_pop(info.m_idPOPRelay) : std::string{},
        .remote_pop = has_info ? render_pop(info.m_idPOPRemote) : std::string{},
        .route = route,
    };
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

void SteamTransport::prepare_relay_pop_discovery() const {
    utils_->InitRelayNetworkAccess();
    static_cast<void>(utils_->CheckPingDataUpToDate(60.0F));
}

RelayNetworkStatus SteamTransport::relay_network_status() const {
    SteamRelayNetworkStatus_t details{};
    static_cast<void>(utils_->GetRelayNetworkStatus(&details));
    return {
        .availability = details.m_eAvail,
        .network_config = details.m_eAvailNetworkConfig,
        .any_relay = details.m_eAvailAnyRelay,
        .ping_measurement_in_progress = details.m_bPingMeasurementInProgress != 0,
        .debug_message = details.m_debugMsg,
    };
}

std::vector<RelayPopCandidate> SteamTransport::ranked_relay_pops() const {
    const int count = utils_->GetPOPCount();
    if (count <= 0) {
        return {};
    }

    std::vector<SteamNetworkingPOPID> pop_ids(static_cast<std::size_t>(count));
    const int filled = utils_->GetPOPList(pop_ids.data(), count);
    if (filled <= 0) {
        return {};
    }
    pop_ids.resize(std::min(static_cast<std::size_t>(filled), pop_ids.size()));

    std::vector<RelayPopCandidate> result;
    result.reserve(pop_ids.size());
    for (const SteamNetworkingPOPID pop : pop_ids) {
        const int ping = utils_->GetDirectPingToPOP(pop);
        const std::string code = render_pop(pop);
        if (ping >= 0 && !code.empty()) {
            result.push_back({.id = pop, .code = code, .direct_ping_ms = ping});
        }
    }
    std::ranges::sort(result, [](const RelayPopCandidate& left, const RelayPopCandidate& right) {
        if (left.direct_ping_ms != right.direct_ping_ms) {
            return left.direct_ping_ms < right.direct_ping_ms;
        }
        return left.code < right.code;
    });
    result.erase(std::unique(result.begin(), result.end(),
                             [](const RelayPopCandidate& left, const RelayPopCandidate& right) {
                                 return left.id == right.id;
                             }),
                 result.end());
    return result;
}

void SteamTransport::force_relay_cluster(const std::string_view pop_code) const {
    const std::string value{pop_code};
    if (!utils_->SetGlobalConfigValueString(k_ESteamNetworkingConfig_SDRClient_ForceRelayCluster,
                                            value.c_str())) {
        throw SteamTransportError("Steam rejected the forced relay cluster setting");
    }
    if (!utils_->SetGlobalConfigValueInt32(k_ESteamNetworkingConfig_P2P_Transport_ICE_Enable,
                                           pop_code.empty() ? -1 : 0)) {
        throw SteamTransportError("Steam rejected the P2P routing policy");
    }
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
        const EResult accept_result = sockets_->AcceptConnection(connection);
        if (accept_result != k_EResultOK) {
            const std::string debug_message = "AcceptConnection failed with EResult " +
                                              std::to_string(static_cast<int>(accept_result));
            const TransportEvent transport_event{
                .type = TransportEvent::Type::disconnected,
                .connection = connection,
                .remote_steam_id = remote_steam_id,
                .old_state = event->m_eOldState,
                .state = event->m_info.m_eState,
                .end_reason = k_ESteamNetConnectionEnd_AppException_Generic,
                .debug_message = debug_message,
                .relay_pop = render_pop(event->m_info.m_idPOPRelay),
                .remote_pop = render_pop(event->m_info.m_idPOPRemote),
                .detailed_status = detailed_connection_status(sockets_, connection),
            };
            sockets_->CloseConnection(connection, k_ESteamNetConnectionEnd_AppException_Generic,
                                      debug_message.c_str(), false);
            emit_event(transport_event);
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
            .old_state = event->m_eOldState,
            .state = event->m_info.m_eState,
            .relay_pop = render_pop(event->m_info.m_idPOPRelay),
            .remote_pop = render_pop(event->m_info.m_idPOPRemote),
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
            .old_state = event->m_eOldState,
            .state = event->m_info.m_eState,
            .relay_pop = render_pop(event->m_info.m_idPOPRelay),
            .remote_pop = render_pop(event->m_info.m_idPOPRemote),
        });
        return;
    }
    if (event->m_info.m_eState == k_ESteamNetworkingConnectionState_ClosedByPeer ||
        event->m_info.m_eState == k_ESteamNetworkingConnectionState_ProblemDetectedLocally) {
        const TransportEvent transport_event{
            .type = TransportEvent::Type::disconnected,
            .connection = connection,
            .remote_steam_id = *known_remote,
            .old_state = event->m_eOldState,
            .state = event->m_info.m_eState,
            .end_reason = event->m_info.m_eEndReason,
            .debug_message = event->m_info.m_szEndDebug,
            .relay_pop = render_pop(event->m_info.m_idPOPRelay),
            .remote_pop = render_pop(event->m_info.m_idPOPRemote),
            .detailed_status = detailed_connection_status(sockets_, connection),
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
