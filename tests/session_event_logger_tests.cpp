#include "steam_tunnel/session_event_logger.hpp"

#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>

#include <chrono>
#include <cstddef>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace {

class DefaultLoggerGuard final {
  public:
    DefaultLoggerGuard() : previous_{spdlog::default_logger()} {}

    ~DefaultLoggerGuard() { spdlog::set_default_logger(std::move(previous_)); }

    DefaultLoggerGuard(const DefaultLoggerGuard&) = delete;
    DefaultLoggerGuard& operator=(const DefaultLoggerGuard&) = delete;

  private:
    std::shared_ptr<spdlog::logger> previous_;
};

std::shared_ptr<spdlog::logger> install_test_logger(std::ostringstream& output,
                                                    const spdlog::level::level_enum level) {
    auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(output);
    auto logger = std::make_shared<spdlog::logger>("session-event-test", std::move(sink));
    logger->set_level(level);
    logger->set_pattern("%l:%v");
    spdlog::set_default_logger(logger);
    return logger;
}

std::size_t count_occurrences(const std::string_view text, const std::string_view value) {
    std::size_t count{};
    std::size_t position{};
    while ((position = text.find(value, position)) != std::string_view::npos) {
        ++count;
        position += value.size();
    }
    return count;
}

} // namespace

TEST_CASE("Session event logger hides UDP activity at info and retains trace diagnostics") {
    DefaultLoggerGuard guard;
    std::ostringstream output;
    const std::shared_ptr<spdlog::logger> logger = install_test_logger(output, spdlog::level::info);
    steam_tunnel::SessionEventLogger event_logger{"test peer"};

    for (std::size_t index = 0; index < 1000U; ++index) {
        event_logger.log(steam_tunnel::SessionState::active,
                         steam_tunnel::SessionEventKind::udp_to_local,
                         "UDP datagram forwarded locally");
        event_logger.log(steam_tunnel::SessionState::active,
                         steam_tunnel::SessionEventKind::udp_to_steam,
                         "UDP datagram forwarded to Steam");
    }
    logger->flush();
    REQUIRE(output.str().empty());

    event_logger.log(steam_tunnel::SessionState::waiting, steam_tunnel::SessionEventKind::lifecycle,
                     "Peer session established");
    logger->flush();
    REQUIRE(output.str().find("info:Session test peer state waiting: Peer session established") !=
            std::string::npos);

    output.str({});
    output.clear();
    logger->set_level(spdlog::level::trace);
    event_logger.log(steam_tunnel::SessionState::active,
                     steam_tunnel::SessionEventKind::udp_to_local,
                     "UDP datagram forwarded locally");
    logger->flush();
    REQUIRE(
        output.str().find("trace:Session test peer state active: UDP datagram forwarded locally") !=
        std::string::npos);
}

TEST_CASE("Session event logger throttles identical UDP errors and reports suppressed repeats") {
    DefaultLoggerGuard guard;
    std::ostringstream output;
    const std::shared_ptr<spdlog::logger> logger =
        install_test_logger(output, spdlog::level::trace);
    steam_tunnel::SessionEventLogger event_logger{"test peer", std::chrono::seconds{30}};
    const auto start = std::chrono::steady_clock::time_point{};

    event_logger.log(steam_tunnel::SessionState::waiting,
                     steam_tunnel::SessionEventKind::udp_runtime_error,
                     "UDP receive failed (error 10061)", start);
    for (std::size_t index = 0; index < 25U; ++index) {
        event_logger.log(steam_tunnel::SessionState::waiting,
                         steam_tunnel::SessionEventKind::udp_runtime_error,
                         "UDP receive failed (error 10061)", start + std::chrono::seconds{10});
    }
    event_logger.log(steam_tunnel::SessionState::waiting,
                     steam_tunnel::SessionEventKind::udp_runtime_error,
                     "UDP send failed (error 10054)", start + std::chrono::seconds{10});
    event_logger.log(steam_tunnel::SessionState::waiting,
                     steam_tunnel::SessionEventKind::udp_runtime_error,
                     "UDP receive failed (error 10061)", start + std::chrono::seconds{30});
    logger->flush();

    const std::string text = output.str();
    REQUIRE(
        text.find("warning:Session test peer state waiting: UDP receive failed (error 10061)") !=
        std::string::npos);
    REQUIRE(text.find("warning:Session test peer state waiting: UDP send failed (error 10054)") !=
            std::string::npos);
    REQUIRE(count_occurrences(text, "UDP receive failed (error 10061)") == 2U);
    REQUIRE(count_occurrences(text, "UDP send failed (error 10054)") == 1U);
    REQUIRE(text.find("25 identical messages suppressed") != std::string::npos);
}
