#include "steam_tunnel/receive_loop.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <exception>
#include <future>
#include <optional>
#include <stop_token>
#include <thread>

TEST_CASE("Steam receive worker keeps polling while its owner waits") {
    using namespace std::chrono_literals;
    std::promise<std::optional<steam_tunnel::ReceiveWaitSample>> first;
    std::promise<std::optional<steam_tunnel::ReceiveWaitSample>> fourth;
    auto first_poll = first.get_future();
    auto fourth_poll = fourth.get_future();
    std::jthread receiver{[&](std::stop_token stop) {
        unsigned polls = 0;
        try {
            steam_tunnel::run_receive_loop(stop, [&](auto wait) {
                ++polls;
                if (polls == 1)
                    first.set_value(wait);
                if (polls == 4)
                    fourth.set_value(wait);
            });
        } catch (...) {
            if (polls < 4)
                fourth.set_exception(std::current_exception());
        }
    }};
    REQUIRE(fourth_poll.wait_for(1s) == std::future_status::ready);
    const auto measured_wait = fourth_poll.get();
    REQUIRE(measured_wait);
    CHECK(measured_wait->elapsed > 0us);
    REQUIRE(first_poll.wait_for(0ms) == std::future_status::ready);
    CHECK_FALSE(first_poll.get());
    receiver.request_stop();
    receiver.join();

    std::stop_source stopped;
    stopped.request_stop();
    bool called = false;
    steam_tunnel::run_receive_loop(stopped.get_token(), [&](auto) { called = true; });
    CHECK_FALSE(called);
}
