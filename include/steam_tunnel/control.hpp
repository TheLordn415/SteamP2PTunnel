#pragma once

#include "steam_tunnel/config.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace steam_tunnel {

/** @brief Commands accepted by the local application controller. */
enum class ControlAction {
    host,
    client,
    join,
    leave,
    cancel,
    apply,
    retry_steam,
    relays,
    shutdown,
    decline_invite,
    kick,
    copy_logs,
    save_logs,
    load_friends,
    invite_friend,
    check_updates
};

/** @brief Owned, validated command crossing from HTTP to the Steam thread. */
struct ControlCommand {
    ControlAction action{};
    std::string id;
    std::uint64_t revision{};
    std::uint64_t lobby_id{};
    std::uint64_t friend_id{};
    std::optional<AppConfig> config;
    bool confirmed{};
};

/** @brief An immutable result retained for polling and duplicate suppression. */
struct ControlResult {
    std::string id;
    std::string state{"running"};
    std::string error_code;
    std::string detail;
};

/** @brief Parses a bounded command document; throws ConfigError for invalid input. */
[[nodiscard]] ControlCommand parse_control_command(std::string_view document);

/** @brief Returns whether editing these settings interrupts the specified role. */
[[nodiscard]] bool settings_interrupt_session(const AppConfig& before, const AppConfig& after,
                                              bool host) noexcept;

} // namespace steam_tunnel
