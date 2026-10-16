#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace steam_tunnel {

/** @brief Top-level operation selected through the command line. */
enum class Command {
    gui,
    host,
    client,
    check_steam,
    version,
};

/** @brief Validated command-line values used to configure the application. */
struct CliOptions {
    Command command{};
    std::optional<std::filesystem::path> config_path;
    std::optional<std::string> target_host;
    std::optional<std::uint16_t> target_port;
    std::optional<std::uint64_t> lobby_id;
    std::optional<std::uint16_t> local_port;
};

/** @brief Reports invalid command-line input. */
class CliError final : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

/** @brief Carries requested command-line help to the executable entry point. */
class CliHelp final : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

/**
 * @brief Parses and validates command-line arguments.
 * @param arguments Complete argument vector including the executable name.
 * @return Parsed command-line options.
 * @throws CliError if the command line is invalid.
 * @throws CliHelp if the user requested help.
 */
[[nodiscard]] CliOptions parse_cli(std::vector<std::string> arguments);

} // namespace steam_tunnel
