#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>

namespace steam_tunnel {

/** @brief Network protocols exposed by one tunnel endpoint. */
enum class ConnectionType : std::uint8_t {
    tcp = 1,
    udp = 2,
    both = 3,
};

/** @brief Returns the canonical lowercase protocol name used in metadata. */
[[nodiscard]] std::string_view connection_type_name(ConnectionType type) noexcept;

/** @brief Returns true when the connection type enables TCP forwarding. */
[[nodiscard]] bool supports_tcp(ConnectionType type) noexcept;

/** @brief Returns true when the connection type enables UDP forwarding. */
[[nodiscard]] bool supports_udp(ConnectionType type) noexcept;

/** @brief Runtime settings loaded from config.json and CLI overrides. */
struct AppConfig {
    static constexpr std::uint32_t steam_app_id = 480;
    std::string expected_project_id{"steam-network-lobby"};
    std::string lobby_type{"friends_only"};
    ConnectionType connection_type{ConnectionType::tcp};
    std::string target_host{"127.0.0.1"};
    std::uint16_t target_port{25565};
    std::string client_bind_host{"127.0.0.1"};
    std::uint16_t client_port{25566};
    std::uint8_t max_clients{8};
    std::uint16_t steam_virtual_port{0};
    std::uint8_t pop_fallback_attempts{3};
    std::uint32_t handshake_timeout_seconds{10};
    std::uint32_t idle_timeout_seconds{60};
    std::uint64_t send_queue_limit_bytes{4ULL * 1024ULL * 1024ULL};
    std::string send_queue_mode{"auto"};
    std::string relay_mode{"auto"};
    std::string relay_pop;
    std::string language{"auto"};
    bool web_ui_enabled{true};
    std::uint16_t web_ui_port{8080};
    bool auto_open_browser{true};
    std::string log_level{"info"};
    bool tcp_latency_diagnostics{false};

    [[nodiscard]] bool operator==(const AppConfig&) const = default;
};

/** @brief Returns the effective per-peer data queue budget. */
[[nodiscard]] std::size_t effective_queue_limit(const AppConfig& config) noexcept;

/** @brief Returns the inclusive end of the bounded preferred-port search. */
[[nodiscard]] std::uint16_t client_port_search_end(std::uint16_t preferred) noexcept;

/** @brief Serializes editable settings in the current configuration format. */
[[nodiscard]] std::string serialize_config(const AppConfig& config);

/** @brief Atomically saves settings, preserving the first replaced file as .bak. */
void save_config(const std::filesystem::path& path, const AppConfig& config);

/** @brief Reports invalid or unreadable application configuration. */
class ConfigError final : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

/**
 * @brief Parses application configuration from a JSON document.
 * @param text JSON document contents.
 * @return Validated configuration, with defaults for omitted fields.
 * @throws ConfigError if the document or a setting is invalid.
 */
[[nodiscard]] AppConfig parse_config(std::string_view text);

/**
 * @brief Loads application configuration from disk.
 * @param path Configuration path. A missing file selects safe defaults.
 * @return Validated application configuration.
 * @throws ConfigError if an existing file cannot be parsed or validated.
 */
[[nodiscard]] AppConfig load_config(const std::filesystem::path& path);

/**
 * @brief Creates a complete default configuration when path does not exist.
 * @param path Destination path. Existing files are preserved unchanged.
 * @throws ConfigError if the missing file cannot be created or written.
 */
void create_default_config_if_missing(const std::filesystem::path& path);

/**
 * @brief Validates all configuration invariants.
 * @param config Configuration to validate.
 * @throws ConfigError if an invariant is violated.
 */
void validate_config(const AppConfig& config);

} // namespace steam_tunnel
