#include "steam_tunnel/status_http_server.hpp"

#include <asio/connect.hpp>
#include <asio/io_context.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/read.hpp>
#include <asio/write.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <thread>

namespace {

std::string request(const std::uint16_t port, const std::string& target) {
    asio::io_context io_context;
    asio::ip::tcp::socket socket{io_context};
    socket.connect({asio::ip::address_v4::loopback(), port});
    const std::string message = "GET " + target + " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
    asio::write(socket, asio::buffer(message));

    std::string response;
    std::array<char, 2048> buffer{};
    std::error_code error;
    for (;;) {
        const std::size_t size = socket.read_some(asio::buffer(buffer), error);
        response.append(buffer.data(), size);
        if (error == asio::error::eof) {
            break;
        }
        REQUIRE_FALSE(error);
    }
    return response;
}

} // namespace

TEST_CASE("Status HTTP server exposes embedded page and immutable JSON snapshot") {
    asio::io_context io_context;
    const auto snapshot = std::make_shared<steam_tunnel::StatusSnapshot>();
    snapshot->application_version = "0.2.0";
    snapshot->mode = "host";
    snapshot->lobby_id = 109775241234567890ULL;
    snapshot->players.push_back({
        .steam_id = 76561198000000001ULL,
        .nickname = "Player",
        .lobby_member = true,
        .connection_state = steam_tunnel::PlayerConnectionState::active,
        .ping_ms = 31,
    });
    const auto server = std::make_shared<steam_tunnel::StatusHttpServer>(
        io_context, [snapshot] { return snapshot; });
    const std::uint16_t port = server->start(0U);
    std::jthread io_thread{[&] { io_context.run(); }};

    const std::string page = request(port, "/");
    REQUIRE(page.starts_with("HTTP/1.1 200 OK"));
    REQUIRE(page.find("Steam P2P Tunnel") != std::string::npos);
    REQUIRE(page.find("fetch('/api/status'") != std::string::npos);

    const std::string status = request(port, "/api/status");
    REQUIRE(status.starts_with("HTTP/1.1 200 OK"));
    REQUIRE(status.find("application/json; charset=utf-8") != std::string::npos);
    REQUIRE(status.find("109775241234567890") != std::string::npos);
    REQUIRE(status.find("\"ping_ms\":31") != std::string::npos);

    const std::string missing = request(port, "/missing");
    REQUIRE(missing.starts_with("HTTP/1.1 404 Not Found"));

    server->stop();
    io_context.stop();
}

TEST_CASE("Status HTTP server reports unavailable snapshot without dereferencing it") {
    asio::io_context io_context;
    const auto server = std::make_shared<steam_tunnel::StatusHttpServer>(
        io_context, [] { return std::shared_ptr<const steam_tunnel::StatusSnapshot>{}; });
    const std::uint16_t port = server->start(0U);
    std::jthread io_thread{[&] { io_context.run(); }};

    const std::string response = request(port, "/api/status");
    REQUIRE(response.starts_with("HTTP/1.1 503 Service Unavailable"));

    server->stop();
    io_context.stop();
}
