#include "steam_tunnel/steam_transport.hpp"

#include <catch2/catch_test_macros.hpp>

#include <limits>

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

TEST_CASE("Combined Steam send queues use lane status instead of shared TCP backlog") {
    using namespace std::chrono_literals;
    using steam_tunnel::DeliveryMode;
    using steam_tunnel::steam_send_queue_status;

    SteamNetConnectionRealTimeStatus_t connection{};
    connection.m_cbPendingReliable = 200000;
    connection.m_cbSentUnackedReliable = 40000;
    connection.m_cbPendingUnreliable = 250;
    connection.m_nSendRateBytesPerSecond = 1000000;
    connection.m_usecQueueTime = 200000;
    std::array<SteamNetConnectionRealTimeLaneStatus_t, 2> lanes{};
    lanes[0].m_cbPendingReliable = connection.m_cbPendingReliable;
    lanes[0].m_cbSentUnackedReliable = connection.m_cbSentUnackedReliable;
    lanes[0].m_usecQueueTime = 201000;
    lanes[1].m_cbPendingUnreliable = connection.m_cbPendingUnreliable;
    lanes[1].m_usecQueueTime = 3000;

    const auto tcp = steam_send_queue_status(connection, lanes, DeliveryMode::reliable);
    CHECK(tcp.pending_bytes == 200000);
    CHECK(tcp.unacked_bytes == 40000);
    CHECK(tcp.estimated_wait == 201ms);

    const auto udp = steam_send_queue_status(connection, lanes, DeliveryMode::unreliable_no_delay);
    CHECK(udp.pending_bytes == 250);
    CHECK(udp.unacked_bytes == 0);
    CHECK(udp.rate_bytes_per_second == 1000000);
    CHECK(udp.estimated_wait == 3ms);
    CHECK(udp.dedicated_udp_lane);

    const auto shared = steam_send_queue_status(connection, std::nullopt,
                                                DeliveryMode::unreliable_no_delay);
    CHECK(shared.pending_bytes == 200250);
    CHECK(shared.unacked_bytes == 40000);
    CHECK(shared.estimated_wait == 200ms);
    CHECK_FALSE(shared.dedicated_udp_lane);

    lanes[1].m_usecQueueTime = std::numeric_limits<SteamNetworkingMicroseconds>::max();
    CHECK_FALSE(steam_send_queue_status(connection, lanes, DeliveryMode::unreliable_no_delay)
                    .estimated_wait);
}
