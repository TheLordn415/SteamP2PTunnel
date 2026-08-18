#include "steam_tunnel/lobby_manager.hpp"

#include <catch2/catch_test_macros.hpp>

namespace {

steam_tunnel::LobbyMetadata valid_metadata() {
    return {
        .project_id = "steam-network-lobby",
        .protocol_version = "1",
        .application_version = "0.4.0",
        .tunnel_type = "tcp",
        .host_steam_id = 76561198000000000ULL,
        .session_status = "waiting",
        .session_nonce = "00112233445566778899aabbccddeeff",
        .max_clients = 8,
    };
}

} // namespace

TEST_CASE("Matching Lobby metadata is accepted") {
    const steam_tunnel::LobbyMetadata metadata = valid_metadata();
    const steam_tunnel::MetadataValidationResult result =
        steam_tunnel::validate_lobby_metadata(metadata, metadata);

    REQUIRE(result.valid);
    REQUIRE(result.error.empty());
}

TEST_CASE("Foreign project metadata is rejected") {
    steam_tunnel::LobbyMetadata actual = valid_metadata();
    const steam_tunnel::LobbyMetadata expected = actual;
    actual.project_id = "spacewar-foreign-project";

    const steam_tunnel::MetadataValidationResult result =
        steam_tunnel::validate_lobby_metadata(actual, expected);

    REQUIRE_FALSE(result.valid);
}

TEST_CASE("Incompatible application version metadata is rejected") {
    steam_tunnel::LobbyMetadata actual = valid_metadata();
    const steam_tunnel::LobbyMetadata expected = actual;
    actual.application_version = "0.1.0";

    const steam_tunnel::MetadataValidationResult result =
        steam_tunnel::validate_lobby_metadata(actual, expected);

    REQUIRE_FALSE(result.valid);
    REQUIRE(result.error == "Lobby application_version is incompatible");
}

TEST_CASE("Mismatched nonce is rejected") {
    steam_tunnel::LobbyMetadata actual = valid_metadata();
    const steam_tunnel::LobbyMetadata expected = actual;
    actual.session_nonce = "ffeeddccbbaa99887766554433221100";

    const steam_tunnel::MetadataValidationResult result =
        steam_tunnel::validate_lobby_metadata(actual, expected);

    REQUIRE_FALSE(result.valid);
}

TEST_CASE("Non-hexadecimal nonce is rejected") {
    steam_tunnel::LobbyMetadata actual = valid_metadata();
    steam_tunnel::LobbyMetadata expected = actual;
    actual.session_nonce = "gg112233445566778899aabbccddeeff";
    expected.session_nonce.clear();

    const steam_tunnel::MetadataValidationResult result =
        steam_tunnel::validate_lobby_metadata(actual, expected);

    REQUIRE_FALSE(result.valid);
}

TEST_CASE("Lobby kick control message round-trips a SteamID") {
    constexpr std::uint64_t steam_id = 76561198000000000ULL;

    const std::string message = steam_tunnel::make_lobby_kick_message(steam_id);

    REQUIRE(steam_tunnel::parse_lobby_kick_message(message) == steam_id);
}

TEST_CASE("Lobby kick parser rejects malformed and unrelated messages") {
    REQUIRE_FALSE(steam_tunnel::parse_lobby_kick_message("hello"));
    REQUIRE_FALSE(steam_tunnel::parse_lobby_kick_message("steam-network-lobby:kick:v1:"));
    REQUIRE_FALSE(steam_tunnel::parse_lobby_kick_message("steam-network-lobby:kick:v1:0"));
    REQUIRE_FALSE(
        steam_tunnel::parse_lobby_kick_message("steam-network-lobby:kick:v1:123extra"));
    REQUIRE_FALSE(steam_tunnel::parse_lobby_kick_message(
        "steam-network-lobby:kick:v2:76561198000000000"));
}

TEST_CASE("Lobby kick encoder rejects a zero SteamID") {
    REQUIRE_THROWS_AS(steam_tunnel::make_lobby_kick_message(0U), std::invalid_argument);
}
