#include "steam_tunnel/tunnel_session.hpp"

#include <asio/io_context.hpp>
#include <asio/ip/address.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/read.hpp>
#include <asio/write.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <ranges>
#include <vector>

namespace {

steam_tunnel::TunnelSessionOptions client_options() {
    steam_tunnel::TunnelSessionOptions options{
        .role = steam_tunnel::SessionRole::client,
        .remote_steam_id = 76561198000000000ULL,
    };
    for (std::size_t index = 0; index < options.session_nonce.size(); ++index) {
        options.session_nonce[index] = static_cast<std::uint8_t>(index);
    }
    return options;
}

std::pair<asio::ip::tcp::socket, asio::ip::tcp::socket>
make_socket_pair(asio::io_context& io_context) {
    asio::ip::tcp::acceptor acceptor{io_context,
                                     asio::ip::tcp::endpoint{asio::ip::address_v4::loopback(), 0}};
    asio::ip::tcp::socket client{io_context};
    client.connect(acceptor.local_endpoint());
    asio::ip::tcp::socket server = acceptor.accept();
    return {std::move(client), std::move(server)};
}

} // namespace

TEST_CASE("Client session emits a validated handshake for a local TCP connection") {
    asio::io_context io_context;
    std::vector<std::vector<std::byte>> sent_messages;
    bool transport_closed = false;
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, client_options(),
        [&](const std::span<const std::byte> message) {
            sent_messages.emplace_back(message.begin(), message.end());
        },
        [] { return 0U; }, [&](int, std::string) { transport_closed = true; });
    session->start();

    auto [local_socket, peer_socket] = make_socket_pair(io_context);
    REQUIRE(session->try_attach_client_socket(std::move(local_socket)));
    REQUIRE_FALSE(session->try_attach_client_socket(std::move(peer_socket)));

    io_context.run_for(std::chrono::milliseconds{20});

    REQUIRE_FALSE(sent_messages.empty());
    const steam_tunnel::Frame handshake =
        steam_tunnel::TunnelProtocol::deserialize(sent_messages.front());
    constexpr steam_tunnel::SemanticVersion expected_version{0, 1, 0};
    REQUIRE(handshake.type == steam_tunnel::FrameType::handshake_request);
    REQUIRE(steam_tunnel::TunnelProtocol::parse_handshake_request(handshake).application_version ==
            expected_version);
    REQUIRE_FALSE(transport_closed);

    session->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}

TEST_CASE("Host session rejects a handshake with the wrong nonce") {
    asio::io_context io_context;
    steam_tunnel::TunnelSessionOptions options = client_options();
    options.role = steam_tunnel::SessionRole::host;
    std::vector<std::vector<std::byte>> sent_messages;
    bool transport_closed = false;
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, options,
        [&](const std::span<const std::byte> message) {
            sent_messages.emplace_back(message.begin(), message.end());
        },
        [] { return 0U; }, [&](int, std::string) { transport_closed = true; });
    session->start();

    steam_tunnel::HandshakeRequest request{
        .application_version = {0, 1, 0},
        .tunnel_type = 1,
        .session_nonce = {},
    };
    const std::vector<std::byte> wire = steam_tunnel::TunnelProtocol::serialize(
        steam_tunnel::TunnelProtocol::make_handshake_request(request));
    session->receive_wire_message(wire);
    io_context.run_for(std::chrono::milliseconds{20});

    REQUIRE(transport_closed);
    REQUIRE(session->state() == steam_tunnel::SessionState::stopped);
    REQUIRE_FALSE(sent_messages.empty());
    const steam_tunnel::Frame response =
        steam_tunnel::TunnelProtocol::deserialize(sent_messages.front());
    REQUIRE(response.type == steam_tunnel::FrameType::handshake_response);
}

TEST_CASE("Host session opens an independent Minecraft Server connection") {
    asio::io_context io_context;
    asio::ip::tcp::acceptor minecraft_server{
        io_context, asio::ip::tcp::endpoint{asio::ip::address_v4::loopback(), 0}};
    bool backend_connected = false;
    std::optional<asio::ip::tcp::socket> backend_socket;
    minecraft_server.async_accept([&](const std::error_code& error, asio::ip::tcp::socket socket) {
        backend_connected = !error;
        if (!error) {
            backend_socket.emplace(std::move(socket));
        }
    });

    steam_tunnel::TunnelSessionOptions options = client_options();
    options.role = steam_tunnel::SessionRole::host;
    options.minecraft_port = minecraft_server.local_endpoint().port();
    std::vector<std::vector<std::byte>> sent_messages;
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, options,
        [&](const std::span<const std::byte> message) {
            sent_messages.emplace_back(message.begin(), message.end());
        },
        [] { return 0U; }, [](int, std::string) {});
    session->start();

    const steam_tunnel::HandshakeRequest request{
        .application_version = options.application_version,
        .tunnel_type = 1,
        .session_nonce = options.session_nonce,
    };
    const std::vector<std::byte> wire = steam_tunnel::TunnelProtocol::serialize(
        steam_tunnel::TunnelProtocol::make_handshake_request(request));
    session->receive_wire_message(wire);
    io_context.run_for(std::chrono::milliseconds{100});

    REQUIRE(backend_connected);
    REQUIRE(session->state() == steam_tunnel::SessionState::active);
    REQUIRE_FALSE(sent_messages.empty());
    const steam_tunnel::Frame response =
        steam_tunnel::TunnelProtocol::deserialize(sent_messages.front());
    REQUIRE(response.type == steam_tunnel::FrameType::handshake_response);
    REQUIRE(response.stream_id != 0U);
    REQUIRE(steam_tunnel::TunnelProtocol::parse_handshake_response(response).result_code == 0U);

    session->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}

TEST_CASE("Active client session forwards bytes in both directions") {
    asio::io_context io_context;
    std::vector<std::vector<std::byte>> sent_messages;
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, client_options(),
        [&](const std::span<const std::byte> message) {
            sent_messages.emplace_back(message.begin(), message.end());
        },
        [] { return 0U; }, [](int, std::string) {});
    session->start();

    auto [local_socket, minecraft_socket] = make_socket_pair(io_context);
    REQUIRE(session->try_attach_client_socket(std::move(local_socket)));
    io_context.run_for(std::chrono::milliseconds{10});

    constexpr std::uint32_t stream_id = 42U;
    const std::vector<std::byte> response = steam_tunnel::TunnelProtocol::serialize(
        steam_tunnel::TunnelProtocol::make_handshake_response(
            stream_id, steam_tunnel::HandshakeResponse{.result_code = 0, .message = {}}));
    session->receive_wire_message(response);
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{10});
    REQUIRE(session->state() == steam_tunnel::SessionState::active);

    const std::array<std::byte, 4> outbound{std::byte{0x01}, std::byte{0x02}, std::byte{0x03},
                                            std::byte{0x04}};
    asio::write(minecraft_socket, asio::buffer(outbound));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});

    REQUIRE(sent_messages.size() >= 2U);
    const steam_tunnel::Frame outbound_frame =
        steam_tunnel::TunnelProtocol::deserialize(sent_messages.back());
    const std::vector<std::byte> expected_outbound{outbound.begin(), outbound.end()};
    REQUIRE(outbound_frame.type == steam_tunnel::FrameType::data);
    REQUIRE(outbound_frame.stream_id == stream_id);
    REQUIRE(outbound_frame.payload == expected_outbound);

    const std::vector<std::byte> inbound_payload{std::byte{0x10}, std::byte{0x20}, std::byte{0x30}};
    const std::vector<std::byte> inbound_wire =
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::Frame{
            .type = steam_tunnel::FrameType::data,
            .stream_id = stream_id,
            .payload = inbound_payload,
        });
    session->receive_wire_message(inbound_wire);
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});

    std::array<std::byte, 3> received{};
    asio::read(minecraft_socket, asio::buffer(received));
    REQUIRE(std::ranges::equal(received, inbound_payload));

    const steam_tunnel::TunnelSessionStatistics statistics = session->statistics();
    REQUIRE(statistics.tcp_to_steam_bytes == outbound.size());
    REQUIRE(statistics.steam_to_tcp_bytes == inbound_payload.size());

    session->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}
