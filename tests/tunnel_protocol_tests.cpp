#include "steam_tunnel/tunnel_protocol.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

steam_tunnel::HandshakeRequest sample_request() {
    steam_tunnel::HandshakeRequest request{
        .application_version = {.major = 0, .minor = 3, .patch = 0},
        .tunnel_type = 1,
    };
    for (std::size_t index = 0; index < request.session_nonce.size(); ++index) {
        request.session_nonce[index] = static_cast<std::uint8_t>(index);
    }
    return request;
}

} // namespace

TEST_CASE("Frame header uses network byte order") {
    steam_tunnel::Frame frame{
        .type = steam_tunnel::FrameType::data,
        .stream_id = 0x01020304U,
        .payload = {std::byte{0xAA}},
    };

    const std::vector<std::byte> wire = steam_tunnel::TunnelProtocol::serialize(frame);

    REQUIRE(wire.size() == steam_tunnel::TunnelProtocol::header_size + 1U);
    REQUIRE(wire[2] == std::byte{0x01});
    REQUIRE(wire[3] == std::byte{0x02});
    REQUIRE(wire[4] == std::byte{0x03});
    REQUIRE(wire[5] == std::byte{0x04});
    REQUIRE(wire[9] == std::byte{0x01});
}

TEST_CASE("Handshake request round trips") {
    const steam_tunnel::HandshakeRequest expected = sample_request();
    const steam_tunnel::Frame encoded =
        steam_tunnel::TunnelProtocol::make_handshake_request(expected);
    const std::vector<std::byte> wire = steam_tunnel::TunnelProtocol::serialize(encoded);
    const steam_tunnel::Frame decoded = steam_tunnel::TunnelProtocol::deserialize(wire);

    REQUIRE(steam_tunnel::TunnelProtocol::parse_handshake_request(decoded) == expected);
}

TEST_CASE("Successful handshake requires a nonzero stream ID") {
    const steam_tunnel::HandshakeResponse response{.result_code = 0, .message = {}};

    REQUIRE_THROWS_AS(steam_tunnel::TunnelProtocol::make_handshake_response(0, response),
                      steam_tunnel::ProtocolError);
}

TEST_CASE("Heartbeat preserves a 64-bit token") {
    constexpr std::uint64_t token = 0x0102030405060708ULL;
    const steam_tunnel::Frame frame =
        steam_tunnel::TunnelProtocol::make_heartbeat(steam_tunnel::FrameType::ping, token);

    REQUIRE(steam_tunnel::TunnelProtocol::parse_heartbeat(frame) == token);
}

TEST_CASE("Oversized data payload is rejected") {
    steam_tunnel::Frame frame{
        .type = steam_tunnel::FrameType::data,
        .stream_id = 1,
        .payload = std::vector<std::byte>(steam_tunnel::TunnelProtocol::max_data_payload_size + 1U),
    };

    REQUIRE_THROWS_AS(steam_tunnel::TunnelProtocol::serialize(frame), steam_tunnel::ProtocolError);
}

TEST_CASE("Malformed frame length is rejected") {
    const steam_tunnel::Frame frame =
        steam_tunnel::TunnelProtocol::make_handshake_request(sample_request());
    std::vector<std::byte> wire = steam_tunnel::TunnelProtocol::serialize(frame);
    wire.pop_back();

    REQUIRE_THROWS_AS(steam_tunnel::TunnelProtocol::deserialize(wire), steam_tunnel::ProtocolError);
}

TEST_CASE("Incompatible wire protocol version is rejected") {
    const steam_tunnel::Frame frame =
        steam_tunnel::TunnelProtocol::make_handshake_request(sample_request());
    std::vector<std::byte> wire = steam_tunnel::TunnelProtocol::serialize(frame);
    wire.front() = std::byte{steam_tunnel::TunnelProtocol::version + 1U};

    REQUIRE_THROWS_AS(steam_tunnel::TunnelProtocol::deserialize(wire), steam_tunnel::ProtocolError);
}
