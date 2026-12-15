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
        .application_version = "0.4.2",
        .mode = "host",
        .tunnel_type = "both",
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
            .pending_unreliable_bytes = 4U,
            .send_queue_limit_bytes = 4'259'840U,
            .tcp_state = "active",
            .udp_state = "active",
            .tcp_bytes_sent = 1024U,
            .tcp_bytes_received = 2048U,
            .udp_bytes_sent = 128U,
            .udp_bytes_received = 256U,
            .udp_datagrams_sent = 3U,
            .udp_datagrams_received = 4U,
            .udp_dropped_datagrams = 1U,
            .bytes_sent = 1152U,
            .bytes_received = 2304U,
        }},
        .generated_at = std::chrono::system_clock::time_point{std::chrono::milliseconds{1234}},
    };

    const nlohmann::json document =
        nlohmann::json::parse(steam_tunnel::serialize_status_snapshot(snapshot));
    REQUIRE(document.at("schema_version") == 2U);
    REQUIRE(document.at("application").at("tunnel_type") == "both");
    REQUIRE(document.at("lobby").at("id") == std::to_string(lobby_id));
    REQUIRE(document.at("local_user").at("steam_id") == std::to_string(steam_id));
    REQUIRE(document.at("players").at(0).at("steam_id") == std::to_string(steam_id));
    REQUIRE(document.at("players").at(0).at("ping_ms") == 27);
    REQUIRE(document.at("players").at(0).at("connection_state") == "active");
    REQUIRE(document.at("players").at(0).at("tcp_state") == "active");
    REQUIRE(document.at("players").at(0).at("udp_state") == "active");
    REQUIRE(document.at("players").at(0).at("pending_unreliable_bytes") == 4U);
    REQUIRE(document.at("players").at(0).at("send_queue_limit_bytes") == 4'259'840U);
    REQUIRE(document.at("players").at(0).at("udp_datagrams_sent") == 3U);
    REQUIRE(document.at("players").at(0).at("udp_dropped_datagrams") == 1U);
    REQUIRE(document.at("players").at(0).at("bytes_sent") == 1152U);
    REQUIRE(document.at("generated_at_unix_ms") == 1234);
}

TEST_CASE("Unavailable status metrics are serialized as null") {
    const steam_tunnel::StatusSnapshot snapshot{
        .application_version = "0.4.2",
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
    REQUIRE(player.at("send_queue_limit_bytes").is_null());
    REQUIRE(player.at("connection_state") == "lobby_only");
}

TEST_CASE("Kicked player state has a stable browser representation") {
    REQUIRE(steam_tunnel::player_connection_state_name(
                steam_tunnel::PlayerConnectionState::kicked) == "kicked");
}

TEST_CASE("Runtime target addresses do not overwrite saved configuration") {
    steam_tunnel::StatusSnapshot snapshot;
    snapshot.config.target_port = 25565;
    snapshot.target_address = "[::1]:28015";
    const auto document = nlohmann::json::parse(steam_tunnel::serialize_status_snapshot(snapshot));
    REQUIRE(document.at("config").at("target_port") == 25565);
    REQUIRE(document.at("application").at("target_address") == "[::1]:28015");
}

TEST_CASE("Update status keeps the installed version and release link separate") {
    steam_tunnel::StatusSnapshot snapshot;
    snapshot.application_version = "0.4.2";
    snapshot.update = {steam_tunnel::UpdateCheckState::checked,
                       steam_tunnel::PublishedRelease{
                           "0.4.10", "https://github.com/TheLordn415/SteamP2PTunnel/releases/tag/0.4.10"}};
    const auto document = nlohmann::json::parse(steam_tunnel::serialize_status_snapshot(snapshot));
    REQUIRE(document.at("application").at("version") == "0.4.2");
    REQUIRE(document.at("update").at("state") == "checked");
    REQUIRE(document.at("update").at("version") == "0.4.10");
    REQUIRE(document.at("update").at("url") == snapshot.update.available->url);
}
