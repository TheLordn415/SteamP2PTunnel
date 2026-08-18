#include "steam_tunnel/status_snapshot.hpp"

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdint>
#include <string>

TEST_CASE("Status snapshot preserves 64-bit Steam identifiers as JSON strings") {
    constexpr std::uint64_t steam_id = 76561198000000001ULL;
    constexpr std::uint64_t lobby_id = 109775241234567890ULL;
    steam_tunnel::StatusSnapshot snapshot{
        .application_version = "0.3.0",
        .mode = "host",
        .tunnel_type = "tcp",
        .lobby_id = lobby_id,
        .session_status = "active",
        .local_steam_id = steam_id,
        .local_nickname = "Host",
        .players = {{
            .steam_id = steam_id,
            .nickname = "Host",
            .lobby_member = true,
            .host = true,
            .connection_state = steam_tunnel::PlayerConnectionState::active,
            .ping_ms = 27,
            .local_connection_quality = 0.99F,
            .pending_reliable_bytes = 12U,
            .bytes_sent = 1024U,
            .bytes_received = 2048U,
        }},
        .generated_at = std::chrono::system_clock::time_point{std::chrono::milliseconds{1234}},
    };

    const nlohmann::json document =
        nlohmann::json::parse(steam_tunnel::serialize_status_snapshot(snapshot));
    REQUIRE(document.at("schema_version") == 1U);
    REQUIRE(document.at("lobby").at("id") == std::to_string(lobby_id));
    REQUIRE(document.at("local_user").at("steam_id") == std::to_string(steam_id));
    REQUIRE(document.at("players").at(0).at("steam_id") == std::to_string(steam_id));
    REQUIRE(document.at("players").at(0).at("ping_ms") == 27);
    REQUIRE(document.at("players").at(0).at("connection_state") == "active");
    REQUIRE(document.at("generated_at_unix_ms") == 1234);
}

TEST_CASE("Unavailable status metrics are serialized as null") {
    const steam_tunnel::StatusSnapshot snapshot{
        .application_version = "0.3.0",
        .mode = "client",
        .players = {{
            .steam_id = 76561198000000002ULL,
            .nickname = "Peer",
            .lobby_member = true,
        }},
    };

    const nlohmann::json player =
        nlohmann::json::parse(steam_tunnel::serialize_status_snapshot(snapshot))
            .at("players")
            .at(0);
    REQUIRE(player.at("ping_ms").is_null());
    REQUIRE(player.at("local_connection_quality").is_null());
    REQUIRE(player.at("relay_pop").is_null());
    REQUIRE(player.at("connection_state") == "lobby_only");
}

TEST_CASE("Kicked player state has a stable browser representation") {
    REQUIRE(steam_tunnel::player_connection_state_name(
                steam_tunnel::PlayerConnectionState::kicked) == "kicked");
}
