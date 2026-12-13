#include "steam_tunnel/control.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <charconv>
#include <utility>

namespace steam_tunnel {

ControlCommand parse_control_command(const std::string_view document) {
    try {
        const auto json = nlohmann::json::parse(document);
        if (!json.is_object())
            throw ConfigError("Command must be an object");
        for (const auto& [key, value] : json.items()) {
            static_cast<void>(value);
            if (key != "action" && key != "id" && key != "revision" && key != "lobby_id" &&
                key != "config" && key != "confirmed" && key != "friend_id")
                throw ConfigError("Unknown command field");
        }
        const std::string action = json.at("action").get<std::string>();
        constexpr std::array names{"host",  "client",      "join",     "leave",    "cancel",
                                   "apply", "retry_steam", "relays",   "shutdown", "decline_invite",
                                   "kick", "copy_logs", "save_logs", "load_friends", "invite_friend",
                                   "check_updates"};
        ControlCommand result;
        bool found{};
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (action == names[i]) {
                result.action = static_cast<ControlAction>(i);
                found = true;
                break;
            }
        }
        if (!found)
            throw ConfigError("Unknown command action");
        result.id = json.at("id").get<std::string>();
        if (result.id.empty() || result.id.size() > 64U)
            throw ConfigError("Invalid command ID");
        for (const char c : result.id) {
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  c == '-' || c == '_'))
                throw ConfigError("Invalid command ID");
        }
        if (json.contains("revision")) {
            if (!json["revision"].is_number_unsigned())
                throw ConfigError("Invalid settings revision");
            result.revision = json["revision"].get<std::uint64_t>();
        }
        if (json.contains("confirmed"))
            result.confirmed = json["confirmed"].get<bool>();
        if (json.contains("config"))
            result.config = parse_config(json["config"].dump());
        if (json.contains("lobby_id")) {
            const auto text = json["lobby_id"].get<std::string>();
            const auto [end, error] =
                std::from_chars(text.data(), text.data() + text.size(), result.lobby_id);
            if (error != std::errc{} || end != text.data() + text.size() || result.lobby_id == 0)
                throw ConfigError("Invalid Lobby or Steam ID");
        }
        if (json.contains("friend_id")) {
            if (result.action != ControlAction::invite_friend)
                throw ConfigError("Unexpected friend ID");
            const auto text = json["friend_id"].get<std::string>();
            const auto [end, error] =
                std::from_chars(text.data(), text.data() + text.size(), result.friend_id);
            if (error != std::errc{} || end != text.data() + text.size() || result.friend_id == 0)
                throw ConfigError("Invalid friend Steam ID");
        }
        if ((result.action == ControlAction::apply || result.action == ControlAction::host) &&
            !result.config)
            throw ConfigError("Configuration is required");
        if ((result.action == ControlAction::join || result.action == ControlAction::kick ||
             result.action == ControlAction::load_friends ||
             result.action == ControlAction::invite_friend) &&
            result.lobby_id == 0)
            throw ConfigError("Lobby or Steam ID is required");
        if (result.action == ControlAction::invite_friend && result.friend_id == 0)
            throw ConfigError("Friend Steam ID is required");
        return result;
    } catch (const nlohmann::json::exception& error) {
        throw ConfigError(std::string{"Invalid command: "} + error.what());
    }
}

bool settings_interrupt_session(const AppConfig& a, const AppConfig& b, const bool host) noexcept {
    const bool common = a.relay_mode != b.relay_mode || a.relay_pop != b.relay_pop ||
                        effective_queue_limit(a) != effective_queue_limit(b) ||
                        a.handshake_timeout_seconds != b.handshake_timeout_seconds ||
                        a.idle_timeout_seconds != b.idle_timeout_seconds;
    return common || (host ? a.target_host != b.target_host || a.target_port != b.target_port ||
                                 a.connection_type != b.connection_type ||
                                 a.lobby_type != b.lobby_type || a.max_clients != b.max_clients ||
                                 a.steam_virtual_port != b.steam_virtual_port
                           : a.client_port != b.client_port ||
                                 a.pop_fallback_attempts != b.pop_fallback_attempts);
}

} // namespace steam_tunnel
