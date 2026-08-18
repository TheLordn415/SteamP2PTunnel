#include "steam_tunnel/repeated_event_throttle.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstddef>
#include <stdexcept>

TEST_CASE("Repeated event throttle emits the first event and summarizes delayed repeats") {
    steam_tunnel::RepeatedEventThrottle throttle{std::chrono::seconds{30}};
    const auto start = std::chrono::steady_clock::time_point{};

    const steam_tunnel::ThrottleDecision first = throttle.observe("UDP receive failed", start);
    REQUIRE(first.emit);
    REQUIRE(first.suppressed_count == 0U);

    for (std::size_t index = 0; index < 100U; ++index) {
        const steam_tunnel::ThrottleDecision repeated =
            throttle.observe("UDP receive failed", start + std::chrono::seconds{29});
        REQUIRE_FALSE(repeated.emit);
    }

    const steam_tunnel::ThrottleDecision summary =
        throttle.observe("UDP receive failed", start + std::chrono::seconds{30});
    REQUIRE(summary.emit);
    REQUIRE(summary.suppressed_count == 100U);
}

TEST_CASE("Repeated event throttle tracks different keys independently") {
    steam_tunnel::RepeatedEventThrottle throttle{std::chrono::seconds{30}};
    const auto start = std::chrono::steady_clock::time_point{};

    REQUIRE(throttle.observe("receive", start).emit);
    REQUIRE_FALSE(throttle.observe("receive", start).emit);
    REQUIRE(throttle.observe("send", start).emit);
    REQUIRE_FALSE(throttle.observe("send", start).emit);

    const steam_tunnel::ThrottleDecision receive =
        throttle.observe("receive", start + std::chrono::seconds{30});
    const steam_tunnel::ThrottleDecision send =
        throttle.observe("send", start + std::chrono::seconds{30});
    REQUIRE(receive.emit);
    REQUIRE(receive.suppressed_count == 1U);
    REQUIRE(send.emit);
    REQUIRE(send.suppressed_count == 1U);
}

TEST_CASE("Repeated event throttle rejects non-positive intervals") {
    REQUIRE_THROWS_AS(steam_tunnel::RepeatedEventThrottle{std::chrono::seconds{0}},
                      std::invalid_argument);
    REQUIRE_THROWS_AS(steam_tunnel::RepeatedEventThrottle{std::chrono::seconds{-1}},
                      std::invalid_argument);
}
