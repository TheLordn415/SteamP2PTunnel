#include "steam_tunnel/logging.hpp"
#include "steam_tunnel/log_file.hpp"

#include <spdlog/logger.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#include <array>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace steam_tunnel {
namespace {

spdlog::level::level_enum parse_level(const std::string_view level) {
    if (level == "trace") {
        return spdlog::level::trace;
    }
    if (level == "debug") {
        return spdlog::level::debug;
    }
    if (level == "info") {
        return spdlog::level::info;
    }
    if (level == "warning") {
        return spdlog::level::warn;
    }
    if (level == "error") {
        return spdlog::level::err;
    }
    if (level == "critical") {
        return spdlog::level::critical;
    }
    throw std::invalid_argument("Unsupported log level");
}

std::string current_date() {
    const std::time_t current =
        std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
    if (localtime_s(&local, &current) != 0) {
        throw std::runtime_error("Cannot determine the local date for logging");
    }
    std::array<char, 11> buffer{};
    if (std::strftime(buffer.data(), buffer.size(), "%Y-%m-%d", &local) == 0U) {
        throw std::runtime_error("Cannot format the local date for logging");
    }
    return buffer.data();
}

} // namespace

std::shared_ptr<LogFile> initialize_logging(const std::string_view level,
                                            const std::filesystem::path& log_directory) {
    std::error_code error;
    std::filesystem::create_directories(log_directory, error);
    if (error) {
        throw std::runtime_error("Cannot create log directory: " + error.message());
    }

    const std::filesystem::path log_path =
        log_directory / ("steam-tunnel-" + current_date() + ".log");
    std::vector<spdlog::sink_ptr> sinks;
    sinks.push_back(std::make_shared<spdlog::sinks::stderr_color_sink_mt>());
    auto file = std::make_shared<LogFile>(log_path);
    sinks.push_back(file->sink());

    auto logger = std::make_shared<spdlog::logger>("steam-tunnel", sinks.begin(), sinks.end());
    logger->set_level(parse_level(level));
    logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%t] [%^%l%$] %v");
    logger->flush_on(spdlog::level::warn);
    spdlog::set_default_logger(std::move(logger));
    return file;
}

void shutdown_logging() noexcept { spdlog::shutdown(); }

} // namespace steam_tunnel
