#include "steam_tunnel/config.hpp"
#include "steam_tunnel/tunnel_protocol.hpp"

#include <asio/ip/address.hpp>
#include <nlohmann/json.hpp>

#include <array>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>
#include <system_error>

namespace steam_tunnel {
namespace {

using Json = nlohmann::json;

constexpr std::array<std::string_view, 18> allowed_keys{
    "steam_app_id",
    "expected_project_id",
    "lobby_type",
    "connection_type",
    "target_host",
    "target_port",
    "client_bind_host",
    "client_port_range_start",
    "client_port_range_end",
    "max_clients",
    "steam_virtual_port",
    "pop_fallback_attempts",
    "handshake_timeout_seconds",
    "idle_timeout_seconds",
    "send_queue_limit_bytes",
    "status_page_enabled",
    "status_page_port",
    "auto_open_status_page",
};

bool is_allowed_key(const std::string_view key) {
    if (key == "log_level") {
        return true;
    }
    for (const std::string_view allowed : allowed_keys) {
        if (allowed == key) {
            return true;
        }
    }
    return false;
}

template <typename Target>
Target read_unsigned(const Json& object, const char* key, const Target current) {
    if (!object.contains(key)) {
        return current;
    }
    if (!object.at(key).is_number_unsigned() && !object.at(key).is_number_integer()) {
        throw ConfigError(std::string{key} + " must be an integer");
    }

    const std::int64_t value = object.at(key).get<std::int64_t>();
    if (value < 0 || static_cast<std::uint64_t>(value) > std::numeric_limits<Target>::max()) {
        throw ConfigError(std::string{key} + " is out of range");
    }
    return static_cast<Target>(value);
}

std::string read_string(const Json& object, const char* key, std::string current) {
    if (!object.contains(key)) {
        return current;
    }
    if (!object.at(key).is_string()) {
        throw ConfigError(std::string{key} + " must be a string");
    }
    return object.at(key).get<std::string>();
}

bool read_bool(const Json& object, const char* key, const bool current) {
    if (!object.contains(key)) {
        return current;
    }
    if (!object.at(key).is_boolean()) {
        throw ConfigError(std::string{key} + " must be a boolean");
    }
    return object.at(key).get<bool>();
}

void validate_target_host(const std::string& host) {
    if (host.empty()) {
        throw ConfigError("target_host must not be empty");
    }
    for (const unsigned char character : host) {
        if (character <= 0x20U || character == 0x7FU) {
            throw ConfigError("target_host contains whitespace or control characters");
        }
    }

    std::error_code error;
    const asio::ip::address address = asio::ip::make_address(host, error);
    if (error) {
        return;
    }
    if (address.is_unspecified() || address.is_multicast()) {
        throw ConfigError("target_host must be a unicast destination");
    }
    if (address.is_v4() && address.to_v4() == asio::ip::address_v4::broadcast()) {
        throw ConfigError("target_host must not be the broadcast address");
    }
}

Json default_config_json() {
    const AppConfig config;
    return Json{
        {"steam_app_id", config.steam_app_id},
        {"expected_project_id", config.expected_project_id},
        {"lobby_type", config.lobby_type},
        {"connection_type", "TCP"},
        {"target_host", config.target_host},
        {"target_port", config.target_port},
        {"client_bind_host", config.client_bind_host},
        {"client_port_range_start", config.client_port_range_start},
        {"client_port_range_end", config.client_port_range_end},
        {"max_clients", config.max_clients},
        {"steam_virtual_port", config.steam_virtual_port},
        {"pop_fallback_attempts", config.pop_fallback_attempts},
        {"handshake_timeout_seconds", config.handshake_timeout_seconds},
        {"idle_timeout_seconds", config.idle_timeout_seconds},
        {"send_queue_limit_bytes", config.send_queue_limit_bytes},
        {"status_page_enabled", config.status_page_enabled},
        {"status_page_port", config.status_page_port},
        {"auto_open_status_page", config.auto_open_status_page},
        {"log_level", config.log_level},
    };
}

ConnectionType read_connection_type(const Json& object) {
    const std::string value = read_string(object, "connection_type", "TCP");
    if (value == "TCP") {
        return ConnectionType::tcp;
    }
    if (value == "UDP") {
        return ConnectionType::udp;
    }
    if (value == "BOTH") {
        return ConnectionType::both;
    }
    throw ConfigError("connection_type must be TCP, UDP, or BOTH");
}

} // namespace

std::string_view connection_type_name(const ConnectionType type) noexcept {
    switch (type) {
    case ConnectionType::tcp:
        return "tcp";
    case ConnectionType::udp:
        return "udp";
    case ConnectionType::both:
        return "both";
    }
    return "unknown";
}

bool supports_tcp(const ConnectionType type) noexcept {
    return type == ConnectionType::tcp || type == ConnectionType::both;
}

bool supports_udp(const ConnectionType type) noexcept {
    return type == ConnectionType::udp || type == ConnectionType::both;
}

AppConfig parse_config(const std::string_view text) {
    Json object;
    try {
        object = Json::parse(text);
    } catch (const Json::exception& error) {
        throw ConfigError(std::string{"Invalid JSON: "} + error.what());
    }

    if (!object.is_object()) {
        throw ConfigError("Configuration root must be a JSON object");
    }
    for (auto iterator = object.begin(); iterator != object.end(); ++iterator) {
        if (!is_allowed_key(iterator.key())) {
            throw ConfigError("Unknown configuration key: " + iterator.key());
        }
    }

    AppConfig config;
    config.steam_app_id = read_unsigned(object, "steam_app_id", config.steam_app_id);
    config.expected_project_id =
        read_string(object, "expected_project_id", std::move(config.expected_project_id));
    config.lobby_type = read_string(object, "lobby_type", std::move(config.lobby_type));
    config.connection_type = read_connection_type(object);
    config.target_host = read_string(object, "target_host", std::move(config.target_host));
    config.target_port = read_unsigned(object, "target_port", config.target_port);
    config.client_bind_host =
        read_string(object, "client_bind_host", std::move(config.client_bind_host));
    config.client_port_range_start =
        read_unsigned(object, "client_port_range_start", config.client_port_range_start);
    config.client_port_range_end =
        read_unsigned(object, "client_port_range_end", config.client_port_range_end);
    config.max_clients = read_unsigned(object, "max_clients", config.max_clients);
    config.steam_virtual_port =
        read_unsigned(object, "steam_virtual_port", config.steam_virtual_port);
    config.pop_fallback_attempts =
        read_unsigned(object, "pop_fallback_attempts", config.pop_fallback_attempts);
    config.handshake_timeout_seconds =
        read_unsigned(object, "handshake_timeout_seconds", config.handshake_timeout_seconds);
    config.idle_timeout_seconds =
        read_unsigned(object, "idle_timeout_seconds", config.idle_timeout_seconds);
    config.send_queue_limit_bytes =
        read_unsigned(object, "send_queue_limit_bytes", config.send_queue_limit_bytes);
    config.status_page_enabled =
        read_bool(object, "status_page_enabled", config.status_page_enabled);
    config.status_page_port = read_unsigned(object, "status_page_port", config.status_page_port);
    config.auto_open_status_page =
        read_bool(object, "auto_open_status_page", config.auto_open_status_page);
    config.log_level = read_string(object, "log_level", std::move(config.log_level));

    validate_config(config);
    return config;
}

AppConfig load_config(const std::filesystem::path& path) {
    std::error_code error;
    if (!std::filesystem::exists(path, error)) {
        if (error) {
            throw ConfigError("Cannot inspect configuration path: " + error.message());
        }
        return AppConfig{};
    }

    std::ifstream input{path, std::ios::binary};
    if (!input) {
        throw ConfigError("Cannot open configuration file: " + path.string());
    }
    std::ostringstream contents;
    contents << input.rdbuf();
    if (!input.good() && !input.eof()) {
        throw ConfigError("Cannot read configuration file: " + path.string());
    }
    return parse_config(contents.str());
}

void create_default_config_if_missing(const std::filesystem::path& path) {
    std::error_code error;
    const bool exists = std::filesystem::exists(path, error);
    if (error) {
        throw ConfigError("Cannot inspect configuration path: " + error.message());
    }
    if (exists) {
        return;
    }

    std::ofstream output{path, std::ios::binary | std::ios::out};
    if (!output) {
        throw ConfigError("Cannot create default configuration file: " + path.string());
    }
    output << default_config_json().dump(2) << '\n';
    output.flush();
    if (!output) {
        throw ConfigError("Cannot write default configuration file: " + path.string());
    }
}

void validate_config(const AppConfig& config) {
    if (config.steam_app_id != 480U) {
        throw ConfigError("steam_app_id must be 480 for the Spacewar prototype");
    }
    if (config.expected_project_id != "steam-network-lobby") {
        throw ConfigError("expected_project_id must be steam-network-lobby");
    }
    if (config.lobby_type != "friends_only") {
        throw ConfigError("lobby_type must be friends_only in version 0.4.2");
    }
    if (config.connection_type != ConnectionType::tcp &&
        config.connection_type != ConnectionType::udp &&
        config.connection_type != ConnectionType::both) {
        throw ConfigError("connection_type must be TCP, UDP, or BOTH");
    }
    validate_target_host(config.target_host);
    if (config.target_port == 0U) {
        throw ConfigError("target_port must be between 1 and 65535");
    }
    if (config.client_bind_host != "127.0.0.1") {
        throw ConfigError("client_bind_host must be 127.0.0.1 in version 0.4.2");
    }
    if (config.client_port_range_start == 0U ||
        config.client_port_range_start > config.client_port_range_end) {
        throw ConfigError("client port range is invalid");
    }
    if (config.max_clients == 0U || config.max_clients > 8U) {
        throw ConfigError("max_clients must be between 1 and 8");
    }
    if (config.pop_fallback_attempts == 0U || config.pop_fallback_attempts > 10U) {
        throw ConfigError("pop_fallback_attempts must be between 1 and 10");
    }
    if (config.handshake_timeout_seconds == 0U) {
        throw ConfigError("handshake_timeout_seconds must be positive");
    }
    if (config.idle_timeout_seconds < config.handshake_timeout_seconds) {
        throw ConfigError("idle_timeout_seconds must not be shorter than the handshake timeout");
    }
    if (config.send_queue_limit_bytes < TunnelProtocol::max_tcp_data_payload_size) {
        throw ConfigError("send_queue_limit_bytes must hold at least one maximum data frame");
    }
    if (config.status_page_port == 0U) {
        throw ConfigError("status_page_port must be between 1 and 65535");
    }

    static const std::set<std::string, std::less<>> valid_log_levels{
        "trace", "debug", "info", "warning", "error", "critical"};
    if (!valid_log_levels.contains(config.log_level)) {
        throw ConfigError("log_level is invalid");
    }
}

} // namespace steam_tunnel
