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

TEST_CASE("Steam send modes map to the exact networking flags") {
    REQUIRE(steam_tunnel::steam_send_flags(steam_tunnel::DeliveryMode::reliable) ==
            k_nSteamNetworkingSend_ReliableNoNagle);
    REQUIRE(steam_tunnel::steam_send_flags(
                steam_tunnel::DeliveryMode::unreliable_no_delay) ==
            k_nSteamNetworkingSend_UnreliableNoDelay);
}

TEST_CASE("Only expected unreliable queue pressure is reported as a dropped datagram") {
    using steam_tunnel::DeliveryMode;
    using steam_tunnel::SendOutcome;

    REQUIRE(steam_tunnel::classify_steam_send_result(DeliveryMode::reliable, k_EResultOK) ==
            SendOutcome::queued);
    REQUIRE_FALSE(steam_tunnel::classify_steam_send_result(DeliveryMode::reliable,
                                                            k_EResultIgnored));
    REQUIRE(steam_tunnel::classify_steam_send_result(DeliveryMode::unreliable_no_delay,
                                                      k_EResultIgnored) ==
            SendOutcome::dropped);
    REQUIRE(steam_tunnel::classify_steam_send_result(DeliveryMode::unreliable_no_delay,
                                                      k_EResultLimitExceeded) ==
            SendOutcome::dropped);
    REQUIRE_FALSE(steam_tunnel::classify_steam_send_result(
        DeliveryMode::unreliable_no_delay, k_EResultInvalidParam));
}
