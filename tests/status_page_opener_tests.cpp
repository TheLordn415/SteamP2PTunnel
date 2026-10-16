#include "steam_tunnel/status_page_opener.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <stdexcept>
#include <string>

TEST_CASE("Status page opener builds the loopback URL and launches only once") {
    std::size_t launch_count{};
    std::string launched_url;
    steam_tunnel::StatusPageOpener opener{
        [&](const std::string_view url) -> steam_tunnel::BrowserLaunchResult {
            ++launch_count;
            launched_url = url;
            return {.opened = true, .error_code = 0};
        }};

    const steam_tunnel::StatusPageOpenResult first = opener.open_once(8080U);
    const steam_tunnel::StatusPageOpenResult repeated = opener.open_once(9080U);

    REQUIRE(first.attempted);
    REQUIRE(first.opened);
    REQUIRE(first.error_code == 0);
    REQUIRE(first.url == "http://127.0.0.1:8080/");
    REQUIRE(launched_url == first.url);
    REQUIRE(opener.attempted());
    REQUIRE_FALSE(repeated.attempted);
    REQUIRE(launch_count == 1U);
}

TEST_CASE("Failed status page launch is not retried") {
    std::size_t launch_count{};
    steam_tunnel::StatusPageOpener opener{
        [&](const std::string_view) -> steam_tunnel::BrowserLaunchResult {
            ++launch_count;
            return {.opened = false, .error_code = 31};
        }};

    const steam_tunnel::StatusPageOpenResult failed = opener.open_once(8080U);
    const steam_tunnel::StatusPageOpenResult repeated = opener.open_once(8080U);

    REQUIRE(failed.attempted);
    REQUIRE_FALSE(failed.opened);
    REQUIRE(failed.error_code == 31);
    REQUIRE_FALSE(repeated.attempted);
    REQUIRE(launch_count == 1U);
}

TEST_CASE("Status page opener rejects an inactive port before consuming its attempt") {
    steam_tunnel::StatusPageOpener opener{
        [](const std::string_view) -> steam_tunnel::BrowserLaunchResult {
            return {.opened = true, .error_code = 0};
        }};

    REQUIRE_THROWS_AS(opener.open_once(0U), std::invalid_argument);
    REQUIRE_FALSE(opener.attempted());
    REQUIRE(opener.open_once(8080U).opened);
}

TEST_CASE("Explicit browser activation reopens the current port without resetting auto launch") {
    std::size_t count{};
    steam_tunnel::StatusPageOpener opener{
        [&](std::string_view) -> steam_tunnel::BrowserLaunchResult {
            ++count;
            return {.opened = true};
        }};
    REQUIRE(opener.open_once(8080).opened);
    REQUIRE(opener.open(9080).url == "http://127.0.0.1:9080/");
    REQUIRE(opener.open(9080).opened);
    REQUIRE_FALSE(opener.open_once(9080).attempted);
    REQUIRE(count == 3);
}
