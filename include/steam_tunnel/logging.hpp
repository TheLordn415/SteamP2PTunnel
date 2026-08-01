#pragma once

#include <filesystem>
#include <string_view>

namespace steam_tunnel {

/**
 * @brief Initializes stderr and dated file logging.
 * @param level Configured minimum log level.
 * @param log_directory Directory that receives steam-tunnel-YYYY-MM-DD.log.
 */
void initialize_logging(std::string_view level,
                        const std::filesystem::path& log_directory = "logs");

/** @brief Flushes and releases all spdlog resources. */
void shutdown_logging() noexcept;

} // namespace steam_tunnel
