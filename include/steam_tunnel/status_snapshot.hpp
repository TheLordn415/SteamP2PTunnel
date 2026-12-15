#pragma once

#include "steam_tunnel/control.hpp"
#include "steam_tunnel/update_checker.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace steam_tunnel {

/** @brief Browser-facing lifecycle state of one Lobby member. */
enum class PlayerConnectionState {
    lobby_only,
    connecting,
    connected,
    active,
    disconnected,
    kicked,
};

/** @brief Returns the stable JSON name of a player connection state. */
[[nodiscard]] std::string_view player_connection_state_name(PlayerConnectionState state) noexcept;

/** @brief Immutable status values collected for one Steam Lobby member. */
struct PlayerStatus {
    std::uint64_t steam_id{};
    std::string nickname;
    bool lobby_member{};
    bool host{};
    PlayerConnectionState connection_state{PlayerConnectionState::lobby_only};
    std::optional<int> ping_ms;
    std::optional<float> local_connection_quality;
    std::optional<float> remote_connection_quality;
    std::optional<std::size_t> pending_reliable_bytes;
    std::optional<std::size_t> pending_unreliable_bytes;
    std::optional<std::size_t> send_queue_limit_bytes;
    std::optional<float> outgoing_bytes_per_second;
    std::optional<float> incoming_bytes_per_second;
    std::optional<std::string> relay_pop;
    std::string tcp_state{"disabled"};
    std::string udp_state{"disabled"};
    std::uint64_t tcp_bytes_sent{};
    std::uint64_t tcp_bytes_received{};
    std::uint64_t udp_bytes_sent{};
    std::uint64_t udp_bytes_received{};
    std::uint64_t udp_datagrams_sent{};
    std::uint64_t udp_datagrams_received{};
    std::uint64_t udp_dropped_datagrams{};
    std::uint64_t bytes_sent{};
    std::uint64_t bytes_received{};
};

/** @brief Immutable application status published to local HTTP readers. */
struct StatusSnapshot {
    std::uint32_t schema_version{2};
    std::string application_version;
    std::string mode;
    std::string tunnel_type{"tcp"};
    std::uint64_t lobby_id{};
    std::string session_status{"starting"};
    std::uint64_t local_steam_id{};
    std::string local_nickname;
    std::vector<PlayerStatus> players;
    std::chrono::system_clock::time_point generated_at{std::chrono::system_clock::now()};
    std::string phase{"choose"};
    std::string error_code;
    std::string error_detail;
    std::uint64_t pending_lobby_id{};
    std::uint16_t local_port{};
    bool busy{};
    std::uint64_t config_revision{1};
    AppConfig config;
    std::vector<ControlResult> operations;
    std::string relays_json{"[]"};
    bool relay_measuring{};
    bool log_operation_busy{};
    std::string ui_url;
    std::string target_address;
    UpdateStatus update;
};

/**
 * @brief Serializes one status snapshot as a UTF-8 JSON document.
 * @param snapshot Snapshot containing no live Steam handles or borrowed data.
 * @return Compact JSON with 64-bit Steam identifiers encoded as strings.
 */
[[nodiscard]] std::string serialize_status_snapshot(const StatusSnapshot& snapshot);

} // namespace steam_tunnel
