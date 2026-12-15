#include "steam_tunnel/status_snapshot.hpp"

#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdint>
#include <string>

namespace steam_tunnel {

std::string_view player_connection_state_name(const PlayerConnectionState state) noexcept {
    switch (state) {
    case PlayerConnectionState::lobby_only:
        return "lobby_only";
    case PlayerConnectionState::connecting:
        return "connecting";
    case PlayerConnectionState::connected:
        return "connected";
    case PlayerConnectionState::active:
        return "active";
    case PlayerConnectionState::disconnected:
        return "disconnected";
    case PlayerConnectionState::kicked:
        return "kicked";
    }
    return "unknown";
}

std::string serialize_status_snapshot(const StatusSnapshot& snapshot) {
    using Json = nlohmann::json;

    Json players = Json::array();
    Json operations = Json::array();
    for (const auto& operation : snapshot.operations) {
        operations.push_back({{"id", operation.id},
                              {"state", operation.state},
                              {"error_code", operation.error_code},
                              {"detail", operation.detail}});
    }
    for (const PlayerStatus& player : snapshot.players) {
        players.push_back({
            {"steam_id", std::to_string(player.steam_id)},
            {"nickname", player.nickname},
            {"lobby_member", player.lobby_member},
            {"host", player.host},
            {"connection_state", player_connection_state_name(player.connection_state)},
            {"ping_ms", player.ping_ms},
            {"local_connection_quality", player.local_connection_quality},
            {"remote_connection_quality", player.remote_connection_quality},
            {"pending_reliable_bytes", player.pending_reliable_bytes},
            {"pending_unreliable_bytes", player.pending_unreliable_bytes},
            {"send_queue_limit_bytes", player.send_queue_limit_bytes},
            {"outgoing_bytes_per_second", player.outgoing_bytes_per_second},
            {"incoming_bytes_per_second", player.incoming_bytes_per_second},
            {"relay_pop", player.relay_pop},
            {"tcp_state", player.tcp_state},
            {"udp_state", player.udp_state},
            {"tcp_bytes_sent", player.tcp_bytes_sent},
            {"tcp_bytes_received", player.tcp_bytes_received},
            {"udp_bytes_sent", player.udp_bytes_sent},
            {"udp_bytes_received", player.udp_bytes_received},
            {"udp_datagrams_sent", player.udp_datagrams_sent},
            {"udp_datagrams_received", player.udp_datagrams_received},
            {"udp_dropped_datagrams", player.udp_dropped_datagrams},
            {"bytes_sent", player.bytes_sent},
            {"bytes_received", player.bytes_received},
        });
    }

    const auto generated_at = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  snapshot.generated_at.time_since_epoch())
                                  .count();
    std::string_view update_state = "idle";
    switch (snapshot.update.state) {
    case UpdateCheckState::checking: update_state = "checking"; break;
    case UpdateCheckState::checked: update_state = "checked"; break;
    case UpdateCheckState::failed: update_state = "failed"; break;
    case UpdateCheckState::idle: break;
    }
    const Json document{
        {"schema_version", snapshot.schema_version},
        {"application",
         {
             {"version", snapshot.application_version},
             {"mode", snapshot.mode},
             {"tunnel_type", snapshot.tunnel_type},
             {"phase", snapshot.phase},
             {"busy", snapshot.busy},
             {"error_code", snapshot.error_code},
             {"error_detail", snapshot.error_detail},
             {"pending_lobby_id", std::to_string(snapshot.pending_lobby_id)},
             {"local_port", snapshot.local_port},
             {"target_address", snapshot.target_address},
         }},
        {"lobby",
         {
             {"id", std::to_string(snapshot.lobby_id)},
             {"session_status", snapshot.session_status},
         }},
        {"local_user",
         {
             {"steam_id", std::to_string(snapshot.local_steam_id)},
             {"nickname", snapshot.local_nickname},
         }},
        {"players", std::move(players)},
        {"config", Json::parse(serialize_config(snapshot.config))},
        {"config_revision", snapshot.config_revision},
        {"effective_queue_limit_bytes", effective_queue_limit(snapshot.config)},
        {"operations", std::move(operations)},
        {"relays", Json::parse(snapshot.relays_json)},
        {"relay_measuring", snapshot.relay_measuring},
        {"log_operation_busy", snapshot.log_operation_busy},
        {"update", {{"state", update_state},
                    {"version", snapshot.update.available ? snapshot.update.available->version : ""},
                    {"url", snapshot.update.available ? snapshot.update.available->url : ""}}},
        {"ui_url", snapshot.ui_url},
        {"generated_at_unix_ms", generated_at},
    };
    return document.dump();
}

} // namespace steam_tunnel
