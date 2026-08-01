#include "steam_tunnel/steam_transport.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("Steam connection diagnostic values have stable readable names") {
    REQUIRE(steam_tunnel::steam_connection_state_name(
                k_ESteamNetworkingConnectionState_FindingRoute) == "FindingRoute");
    REQUIRE(steam_tunnel::steam_connection_end_name(
                k_ESteamNetConnectionEnd_Local_ManyRelayConnectivity) ==
            "Local_ManyRelayConnectivity");
    REQUIRE(steam_tunnel::steam_connection_end_name(k_ESteamNetConnectionEnd_Misc_Timeout) ==
            "Misc_Timeout");
    REQUIRE(steam_tunnel::steam_networking_availability_name(
                k_ESteamNetworkingAvailability_Current) == "Current");
}

TEST_CASE("Unknown Steam connection end codes retain their diagnostic category") {
    REQUIRE(steam_tunnel::steam_connection_end_name(3010) == "Local");
    REQUIRE(steam_tunnel::steam_connection_end_name(4010) == "Remote");
    REQUIRE(steam_tunnel::steam_connection_end_name(5999) == "Misc");
    REQUIRE(steam_tunnel::steam_connection_end_name(9999) == "Unknown");
}
