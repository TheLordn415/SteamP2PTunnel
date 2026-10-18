#pragma once

#include <filesystem>
#include <memory>
#include <string_view>

namespace steam_tunnel {
class LogFile;

/**
 * @brief Initializes stderr and dated file logging.
 * @param level Configured minimum log level.
 * @param log_directory Directory that receives steam-tunnel-YYYY-MM-DD.log.
 */
[[nodiscard]] std::shared_ptr<LogFile>
initialize_logging(std::string_view level, const std::filesystem::path& log_directory = "logs");

/** @brief Flushes and releases all spdlog resources. */
void shutdown_logging() noexcept;

} // namespace steam_tunnel
