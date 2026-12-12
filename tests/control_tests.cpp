#include "steam_tunnel/control.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("Control parser preserves 64-bit identities and rejects ambiguous input") {
    const auto c = steam_tunnel::parse_control_command(
        R"({"action":"join","id":"request-1","lobby_id":"109775241234567890"})");
    REQUIRE(c.action == steam_tunnel::ControlAction::join);
    REQUIRE(c.lobby_id == 109775241234567890ULL);
    for (const auto text : {R"({"action":"unknown","id":"1"})", R"({"action":"host","id":"1"})",
                            R"({"action":"join","id":"1","lobby_id":109775241234567890})",
                            R"({"action":"join","id":"1","lobby_id":"1extra"})",
                            R"({"action":"apply","id":"1","config":{},"revision":-1})",
                            R"({"action":"leave","id":"1","unexpected":true})"}) {
        REQUIRE_THROWS_AS(steam_tunnel::parse_control_command(text), steam_tunnel::ConfigError);
    }
}

TEST_CASE("Settings changes affect only the role that uses them") {
    steam_tunnel::AppConfig before, after;
    after.language = "uk";
    after.log_level = "debug";
    after.tcp_latency_diagnostics = true;
    REQUIRE_FALSE(steam_tunnel::settings_interrupt_session(before, after, true));
    REQUIRE_FALSE(steam_tunnel::settings_interrupt_session(before, after, false));
    after.client_port++;
    REQUIRE_FALSE(steam_tunnel::settings_interrupt_session(before, after, true));
    REQUIRE(steam_tunnel::settings_interrupt_session(before, after, false));
    after = before;
    after.target_port++;
    REQUIRE(steam_tunnel::settings_interrupt_session(before, after, true));
    REQUIRE_FALSE(steam_tunnel::settings_interrupt_session(before, after, false));
    after = before;
    after.relay_mode = "manual";
    after.relay_pop = "iad";
    REQUIRE(steam_tunnel::settings_interrupt_session(before, after, false));
    after = before;
    after.send_queue_mode = "manual";
    REQUIRE_FALSE(steam_tunnel::settings_interrupt_session(before, after, true));
}
