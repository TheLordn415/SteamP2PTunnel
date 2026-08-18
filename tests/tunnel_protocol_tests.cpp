#include "steam_tunnel/tunnel_protocol.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

steam_tunnel::SessionOpenRequest sample_request() {
    steam_tunnel::SessionOpenRequest request{
        .application_version = {.major = 0, .minor = 3, .patch = 0},
        .connection_type = steam_tunnel::ConnectionType::tcp,
    };
    for (std::size_t index = 0; index < request.session_nonce.size(); ++index) {
        request.session_nonce[index] = static_cast<std::uint8_t>(index);
    }
    return request;
}

} // namespace

TEST_CASE("Frame header uses network byte order") {
    steam_tunnel::Frame frame{
        .type = steam_tunnel::FrameType::tcp_data,
        .channel_id = 0x01020304U,
        .payload = {std::byte{0xAA}},
    };
    const std::vector<std::byte> wire = steam_tunnel::TunnelProtocol::serialize(frame);
    REQUIRE(wire[0] == std::byte{2});
    REQUIRE(wire[2] == std::byte{0x01});
    REQUIRE(wire[3] == std::byte{0x02});
    REQUIRE(wire[4] == std::byte{0x03});
    REQUIRE(wire[5] == std::byte{0x04});
    REQUIRE(wire[9] == std::byte{0x01});
}

TEST_CASE("Session open request round trips") {
    const steam_tunnel::SessionOpenRequest expected = sample_request();
    const steam_tunnel::Frame encoded = steam_tunnel::TunnelProtocol::make_session_open(expected);
    const steam_tunnel::Frame decoded = steam_tunnel::TunnelProtocol::deserialize(
        steam_tunnel::TunnelProtocol::serialize(encoded));
    REQUIRE(steam_tunnel::TunnelProtocol::parse_session_open(decoded) == expected);
}

TEST_CASE("Session and TCP results enforce channel scope") {
    const steam_tunnel::ResultMessage result{.result_code = 0U, .message = {}};
    REQUIRE_NOTHROW(steam_tunnel::TunnelProtocol::make_result(
        steam_tunnel::FrameType::session_open_response, 0U, result));
    REQUIRE_THROWS_AS(steam_tunnel::TunnelProtocol::make_result(
                          steam_tunnel::FrameType::session_open_response, 1U, result),
                      steam_tunnel::ProtocolError);
    REQUIRE_THROWS_AS(steam_tunnel::TunnelProtocol::make_result(
                          steam_tunnel::FrameType::tcp_open_response, 0U, result),
                      steam_tunnel::ProtocolError);
}

TEST_CASE("Heartbeat preserves a 64-bit token") {
    constexpr std::uint64_t token = 0x0102030405060708ULL;
    const steam_tunnel::Frame frame = steam_tunnel::TunnelProtocol::make_heartbeat(
        steam_tunnel::FrameType::ping, token);
    REQUIRE(steam_tunnel::TunnelProtocol::parse_heartbeat(frame) == token);
}

TEST_CASE("Oversized TCP data payload is rejected") {
    steam_tunnel::Frame frame{
        .type = steam_tunnel::FrameType::tcp_data,
        .channel_id = 1U,
        .payload = std::vector<std::byte>(
            steam_tunnel::TunnelProtocol::max_tcp_data_payload_size + 1U),
    };
    REQUIRE_THROWS_AS(steam_tunnel::TunnelProtocol::serialize(frame),
                      steam_tunnel::ProtocolError);
}

TEST_CASE("UDP datagrams preserve empty payloads and enforce their maximum") {
    const steam_tunnel::Frame empty{
        .type = steam_tunnel::FrameType::udp_datagram,
        .channel_id = steam_tunnel::TunnelProtocol::udp_channel_id,
        .payload = {},
    };
    REQUIRE(steam_tunnel::TunnelProtocol::deserialize(
                steam_tunnel::TunnelProtocol::serialize(empty))
                .payload.empty());

    steam_tunnel::Frame oversized = empty;
    oversized.payload.resize(steam_tunnel::TunnelProtocol::max_udp_datagram_payload_size + 1U);
    REQUIRE_THROWS_AS(steam_tunnel::TunnelProtocol::serialize(oversized),
                      steam_tunnel::ProtocolError);
}

TEST_CASE("Malformed frame length is rejected") {
    std::vector<std::byte> wire = steam_tunnel::TunnelProtocol::serialize(
        steam_tunnel::TunnelProtocol::make_session_open(sample_request()));
    wire[9] = std::byte{0xFF};
    REQUIRE_THROWS_AS(steam_tunnel::TunnelProtocol::deserialize(wire),
                      steam_tunnel::ProtocolError);
}

TEST_CASE("Incompatible wire protocol version is rejected") {
    std::vector<std::byte> wire = steam_tunnel::TunnelProtocol::serialize(
        steam_tunnel::TunnelProtocol::make_session_open(sample_request()));
    wire[0] = std::byte{1};
    REQUIRE_THROWS_AS(steam_tunnel::TunnelProtocol::deserialize(wire),
                      steam_tunnel::ProtocolError);
}
