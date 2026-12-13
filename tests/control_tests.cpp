#include "steam_tunnel/control.hpp"
#include "steam_tunnel/lobby_invitations.hpp"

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

TEST_CASE("Friends commands require their lobby and a string friend ID for invitations") {
    using namespace steam_tunnel;
    const auto invite = parse_control_command(
        R"({"action":"invite_friend","id":"one","lobby_id":"109775241234567890","friend_id":"76561198000000003"})");
    CHECK(invite.action == ControlAction::invite_friend);
    CHECK(invite.lobby_id == 109775241234567890ULL);
    CHECK(invite.friend_id == 76561198000000003ULL);
    CHECK(parse_control_command(R"({"action":"load_friends","id":"one","lobby_id":"1"})").action ==
          ControlAction::load_friends);
    for (const auto text : {
        R"({"action":"load_friends","id":"one"})",
        R"({"action":"load_friends","id":"one","lobby_id":"1","friend_id":"2"})",
        R"({"action":"invite_friend","id":"one","lobby_id":"1"})",
        R"({"action":"invite_friend","id":"one","friend_id":"2"})",
        R"({"action":"invite_friend","id":"one","lobby_id":"1","friend_id":2})",
        R"({"action":"invite_friend","id":"one","lobby_id":"1","friend_id":"2x"})",
        R"({"action":"invite_friend","id":"one","lobby_id":"1","friend_id":"0"})",
    }) {
        CHECK_THROWS_AS(parse_control_command(text), ConfigError);
    }
}

TEST_CASE("Steam invitations share a per-lobby cooldown and permit retry after refusal") {
    using namespace std::chrono_literals;
    using namespace steam_tunnel;
    LobbyInvitations invitations;
    invitations.begin_lobby(1);
    const auto now = InviteClock::time_point{} + 1s;
    bool accepted{};
    int calls{};
    const auto send = [&] {
        ++calls;
        return accepted;
    };
    CHECK(invitations.send(2, 30, true, false, false, now, send) == "friends_lobby_changed");
    CHECK(invitations.send(1, 30, false, false, false, now, send) == "friend_unavailable");
    CHECK(invitations.send(1, 30, true, true, false, now, send) == "friend_in_lobby");
    CHECK(invitations.send(1, 30, true, false, true, now, send) == "friend_kicked");
    CHECK(calls == 0);
    CHECK(invitations.send(1, 30, true, false, false, now, send) == "friend_invite_failed");
    accepted = true;
    CHECK(invitations.send(1, 30, true, false, false, now, send).empty());
    invitations.begin_lobby(1);
    CHECK(invitations.send(1, 30, true, false, false, now + 59999ms, send) ==
          "friend_invite_cooldown");
    CHECK(calls == 2);
    CHECK(invitations.send(1, 30, true, false, false, now + 60s, send).empty());
    invitations.begin_lobby(2);
    CHECK(invitations.send(1, 30, true, false, false, now + 60s, send) == "friends_lobby_changed");
    CHECK(invitations.send(2, 30, true, false, false, now + 60s, send).empty());
    CHECK(calls == 4);
}
