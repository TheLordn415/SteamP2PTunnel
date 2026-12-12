#include "steam_tunnel/config.hpp"
#include "steam_tunnel/tunnel_protocol.hpp"

#include <Windows.h>
#include <asio/ip/address.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>
#include <system_error>

namespace steam_tunnel {
namespace {

using Json = nlohmann::json;

constexpr std::array<std::string_view, 28> allowed_keys{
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
    "web_ui_enabled",
    "web_ui_port",
    "auto_open_browser",
    "status_page_enabled",
    "status_page_port",
    "auto_open_status_page",
    "client_port",
    "send_queue_mode",
    "relay_mode",
    "relay_pop",
    "language",
    "log_level",
    "tcp_latency_diagnostics",
};

bool is_allowed_key(const std::string_view key) {
    for (const std::string_view allowed : allowed_keys) {
        if (allowed == key) {
            return true;
        }
    }
    return false;
}

const char* config_key(const Json& object, const char* current, const char* legacy) {
    if (object.contains(current) && object.contains(legacy)) {
        throw ConfigError(std::string{"Use only "} + current + ", without legacy key " + legacy);
    }
    return object.contains(legacy) ? legacy : current;
}

template <typename Target>
Target read_unsigned(const Json& object, const char* key, const Target current) {
    if (!object.contains(key)) {
        return current;
    }
    if (!object.at(key).is_number_unsigned() && !object.at(key).is_number_integer()) {
        throw ConfigError(std::string{key} + " must be an integer");
    }

    if (object.at(key).is_number_integer() && !object.at(key).is_number_unsigned() &&
        object.at(key).get<std::int64_t>() < 0) {
        throw ConfigError(std::string{key} + " is out of range");
    }
    const std::uint64_t value = object.at(key).get<std::uint64_t>();
    if (value > std::numeric_limits<Target>::max()) {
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

Json config_json(const AppConfig& config) {
    std::string protocol{connection_type_name(config.connection_type)};
    std::ranges::transform(protocol, protocol.begin(), [](char c) {
        return static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    });
    return Json{
        {"lobby_type", config.lobby_type},
        {"connection_type", protocol},
        {"target_host", config.target_host},
        {"target_port", config.target_port},
        {"client_port", config.client_port},
        {"max_clients", config.max_clients},
        {"steam_virtual_port", config.steam_virtual_port},
        {"pop_fallback_attempts", config.pop_fallback_attempts},
        {"handshake_timeout_seconds", config.handshake_timeout_seconds},
        {"idle_timeout_seconds", config.idle_timeout_seconds},
        {"send_queue_limit_bytes", config.send_queue_limit_bytes},
        {"send_queue_mode", config.send_queue_mode},
        {"relay_mode", config.relay_mode},
        {"relay_pop", config.relay_pop},
        {"language", config.language},
        {"web_ui_enabled", config.web_ui_enabled},
        {"web_ui_port", config.web_ui_port},
        {"auto_open_browser", config.auto_open_browser},
        {"log_level", config.log_level},
        {"tcp_latency_diagnostics", config.tcp_latency_diagnostics},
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

void write_atomically(const std::filesystem::path& path, const std::string& contents,
                      const bool replace) {
    auto temporary = path;
    temporary += L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." +
                 std::to_wstring(GetCurrentThreadId());
    // CREATE_NEW protects unrelated stale files and separates concurrent initial writers.
    const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        throw ConfigError("Cannot create temporary configuration file");
    DWORD written{};
    const bool saved = WriteFile(file, contents.data(), static_cast<DWORD>(contents.size()),
                                 &written, nullptr) != FALSE &&
                       written == contents.size() && FlushFileBuffers(file) != FALSE;
    const bool closed = CloseHandle(file) != FALSE;
    if (saved && closed) {
        const DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
        if (MoveFileExW(temporary.c_str(), path.c_str(), flags))
            return;
        const DWORD error = GetLastError();
        if (!replace && (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS)) {
            DeleteFileW(temporary.c_str());
            return;
        }
    }
    DeleteFileW(temporary.c_str());
    throw ConfigError("Cannot atomically save configuration");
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
    if (read_unsigned(object, "steam_app_id", AppConfig::steam_app_id) != AppConfig::steam_app_id) {
        throw ConfigError("steam_app_id must be 480 for the Spacewar prototype");
    }
    config.expected_project_id =
        read_string(object, "expected_project_id", std::move(config.expected_project_id));
    config.lobby_type = read_string(object, "lobby_type", std::move(config.lobby_type));
    config.connection_type = read_connection_type(object);
    config.target_host = read_string(object, "target_host", std::move(config.target_host));
    config.target_port = read_unsigned(object, "target_port", config.target_port);
    config.client_bind_host =
        read_string(object, "client_bind_host", std::move(config.client_bind_host));
    const auto legacy_start = read_unsigned(object, "client_port_range_start", config.client_port);
    const auto legacy_end = read_unsigned(object, "client_port_range_end", legacy_start);
    if (legacy_start == 0U || legacy_start > legacy_end) {
        throw ConfigError("client port range is invalid");
    }
    config.client_port = read_unsigned(object, "client_port", legacy_start);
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
    config.send_queue_mode = read_string(object, "send_queue_mode", config.send_queue_mode);
    config.relay_mode = read_string(object, "relay_mode", config.relay_mode);
    config.relay_pop = read_string(object, "relay_pop", config.relay_pop);
    config.language = read_string(object, "language", config.language);
    config.web_ui_enabled = read_bool(
        object, config_key(object, "web_ui_enabled", "status_page_enabled"), config.web_ui_enabled);
    config.web_ui_port = read_unsigned(
        object, config_key(object, "web_ui_port", "status_page_port"), config.web_ui_port);
    config.auto_open_browser =
        read_bool(object, config_key(object, "auto_open_browser", "auto_open_status_page"),
                  config.auto_open_browser);
    config.log_level = read_string(object, "log_level", std::move(config.log_level));
    config.tcp_latency_diagnostics =
        read_bool(object, "tcp_latency_diagnostics", config.tcp_latency_diagnostics);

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

    write_atomically(path, serialize_config(AppConfig{}), false);
}

void validate_config(const AppConfig& config) {
    if (config.steam_app_id != 480U) {
        throw ConfigError("steam_app_id must be 480 for the Spacewar prototype");
    }
    if (config.expected_project_id != "steam-network-lobby") {
        throw ConfigError("expected_project_id must be steam-network-lobby");
    }
    if (config.lobby_type != "friends_only" && config.lobby_type != "private") {
        throw ConfigError("lobby_type must be friends_only or private");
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
    if (config.client_port == 0U) {
        throw ConfigError("client_port must be between 1 and 65535");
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
    if (config.send_queue_limit_bytes < TunnelProtocol::max_tcp_data_payload_size ||
        config.send_queue_limit_bytes > 64ULL * 1024ULL * 1024ULL) {
        throw ConfigError("send_queue_limit_bytes must hold at least one maximum data frame");
    }
    if (config.send_queue_mode != "auto" && config.send_queue_mode != "manual") {
        throw ConfigError("send_queue_mode must be auto or manual");
    }
    if (config.relay_mode != "auto" && config.relay_mode != "manual") {
        throw ConfigError("relay_mode must be auto or manual");
    }
    if (config.relay_pop.size() > 8U ||
        !std::ranges::all_of(
            config.relay_pop,
            [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }) ||
        (config.relay_mode == "manual" && config.relay_pop.empty())) {
        throw ConfigError("relay_pop must be a Steam POP code");
    }
    if (config.language != "auto" && config.language != "en" && config.language != "ru" &&
        config.language != "uk") {
        throw ConfigError("language must be auto, en, ru, or uk");
    }
    if (config.web_ui_port == 0U) {
        throw ConfigError("web_ui_port must be between 1 and 65535");
    }

    static const std::set<std::string, std::less<>> valid_log_levels{
        "trace", "debug", "info", "warning", "error", "critical"};
    if (!valid_log_levels.contains(config.log_level)) {
        throw ConfigError("log_level is invalid");
    }
}

std::size_t effective_queue_limit(const AppConfig& config) noexcept {
    return config.send_queue_mode == "auto"
               ? 4U * 1024U * 1024U
               : static_cast<std::size_t>(config.send_queue_limit_bytes);
}

std::uint16_t client_port_search_end(const std::uint16_t preferred) noexcept {
    return static_cast<std::uint16_t>(std::min(65535U, static_cast<unsigned>(preferred) + 100U));
}

std::string serialize_config(const AppConfig& config) {
    validate_config(config);
    return config_json(config).dump(2) + '\n';
}

void save_config(const std::filesystem::path& path, const AppConfig& config) {
    const std::string contents = serialize_config(config);
    std::error_code error;
    if (std::filesystem::exists(path, error)) {
        auto backup = path;
        backup += L".bak";
        if (!std::filesystem::exists(backup, error) &&
            !std::filesystem::copy_file(path, backup, std::filesystem::copy_options::none, error)) {
            throw ConfigError("Cannot back up configuration: " + error.message());
        }
    }
    if (error) {
        throw ConfigError("Cannot inspect configuration: " + error.message());
    }
    write_atomically(path, contents, true);
}

} // namespace steam_tunnel
