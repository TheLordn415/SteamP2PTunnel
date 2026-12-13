#include "steam_tunnel/lobby_manager.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>

namespace {

steam_tunnel::LobbyMetadata valid_metadata() {
    return {
        .project_id = "steam-network-lobby",
        .protocol_version = "1",
        .application_version = std::string{steam_tunnel::application_version},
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
    REQUIRE(steam_tunnel::LobbyMetadata{}.application_version == steam_tunnel::application_version);
}

TEST_CASE("Client can adopt supported Host protocols while rejecting unrecognized types") {
    auto actual = valid_metadata();
    auto expected = actual;
    expected.tunnel_type.clear();
    for (const auto type : {"tcp", "udp", "both"}) {
        actual.tunnel_type = type;
        REQUIRE(steam_tunnel::validate_lobby_metadata(actual, expected).valid);
    }
    actual.tunnel_type = "unknown";
    REQUIRE_FALSE(steam_tunnel::validate_lobby_metadata(actual, expected).valid);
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
    REQUIRE_FALSE(steam_tunnel::parse_lobby_kick_message("steam-network-lobby:kick:v1:123extra"));
    REQUIRE_FALSE(
        steam_tunnel::parse_lobby_kick_message("steam-network-lobby:kick:v2:76561198000000000"));
}

TEST_CASE("Lobby kick encoder rejects a zero SteamID") {
    REQUIRE_THROWS_AS(steam_tunnel::make_lobby_kick_message(0U), std::invalid_argument);
}

TEST_CASE("Lobby membership flags preserve removal priority") {
    using steam_tunnel::LobbyMembershipChange;

    REQUIRE(steam_tunnel::classify_lobby_membership_change(k_EChatMemberStateChangeEntered) ==
            LobbyMembershipChange::entered);
    REQUIRE(steam_tunnel::classify_lobby_membership_change(k_EChatMemberStateChangeLeft) ==
            LobbyMembershipChange::left);
    REQUIRE(steam_tunnel::classify_lobby_membership_change(k_EChatMemberStateChangeDisconnected) ==
            LobbyMembershipChange::disconnected);
    REQUIRE(steam_tunnel::classify_lobby_membership_change(k_EChatMemberStateChangeKicked) ==
            LobbyMembershipChange::kicked);
    REQUIRE(steam_tunnel::classify_lobby_membership_change(k_EChatMemberStateChangeBanned) ==
            LobbyMembershipChange::banned);

    const std::uint32_t every_flag =
        k_EChatMemberStateChangeEntered | k_EChatMemberStateChangeLeft |
        k_EChatMemberStateChangeDisconnected | k_EChatMemberStateChangeKicked |
        k_EChatMemberStateChangeBanned;
    REQUIRE(steam_tunnel::classify_lobby_membership_change(every_flag) ==
            LobbyMembershipChange::banned);
    REQUIRE_FALSE(steam_tunnel::classify_lobby_membership_change(0U));
}

TEST_CASE("Only a local departure invalidates the active Lobby") {
    constexpr std::uint64_t local_steam_id = 76561198000000000ULL;
    constexpr std::uint64_t remote_steam_id = 76561198000000001ULL;
    constexpr std::uint64_t lobby_id = 109775241234567890ULL;

    REQUIRE(steam_tunnel::invalidates_local_lobby(
        {.lobby_id = lobby_id,
         .steam_id = local_steam_id,
         .change = steam_tunnel::LobbyMembershipChange::disconnected},
        local_steam_id));
    REQUIRE_FALSE(steam_tunnel::invalidates_local_lobby(
        {.lobby_id = lobby_id,
         .steam_id = local_steam_id,
         .change = steam_tunnel::LobbyMembershipChange::entered},
        local_steam_id));
    REQUIRE_FALSE(
        steam_tunnel::invalidates_local_lobby({.lobby_id = lobby_id,
                                               .steam_id = remote_steam_id,
                                               .change = steam_tunnel::LobbyMembershipChange::left},
                                              local_steam_id));
}

TEST_CASE("Lobby ownership requires the local member and expected owner") {
    using steam_tunnel::LobbyOwnershipStatus;

    constexpr std::uint64_t lobby_id = 109775241234567890ULL;
    constexpr std::uint64_t local_steam_id = 76561198000000000ULL;
    constexpr std::uint64_t host_steam_id = 76561198000000001ULL;
    constexpr std::uint64_t replacement_owner_id = 76561198000000002ULL;
    const std::array members{local_steam_id, host_steam_id};

    REQUIRE(steam_tunnel::evaluate_lobby_ownership(lobby_id, local_steam_id, host_steam_id,
                                                   host_steam_id,
                                                   members) == LobbyOwnershipStatus::valid);
    REQUIRE(steam_tunnel::evaluate_lobby_ownership(0U, local_steam_id, host_steam_id, host_steam_id,
                                                   members) == LobbyOwnershipStatus::inactive);
    REQUIRE(steam_tunnel::evaluate_lobby_ownership(lobby_id, replacement_owner_id, host_steam_id,
                                                   host_steam_id, members) ==
            LobbyOwnershipStatus::local_user_missing);
    REQUIRE(steam_tunnel::evaluate_lobby_ownership(lobby_id, local_steam_id, host_steam_id,
                                                   replacement_owner_id, members) ==
            LobbyOwnershipStatus::owner_mismatch);
}
