#include "steam_tunnel/tcp_connector.hpp"
#include "steam_tunnel/tcp_server.hpp"

#include <asio/io_context.hpp>
#include <asio/ip/address.hpp>
#include <asio/ip/tcp.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>

TEST_CASE("TcpServer rejects non-loopback bind addresses") {
    asio::io_context io_context;
    const auto server = std::make_shared<steam_tunnel::TcpServer>(io_context);

    REQUIRE_THROWS_AS(
        server->start("0.0.0.0", 25566, 25600, std::nullopt, [](asio::ip::tcp::socket) {}),
        steam_tunnel::TcpServerError);
}

TEST_CASE("TcpServer reports an occupied diagnostic port") {
    asio::io_context io_context;
    asio::ip::tcp::acceptor blocker{io_context,
                                    asio::ip::tcp::endpoint{asio::ip::address_v4::loopback(), 0}};
    const std::uint16_t occupied_port = blocker.local_endpoint().port();
    const auto server = std::make_shared<steam_tunnel::TcpServer>(io_context);

    REQUIRE_THROWS_AS(server->start("127.0.0.1", occupied_port, occupied_port, occupied_port,
                                    [](asio::ip::tcp::socket) {}),
                      steam_tunnel::TcpServerError);
}

TEST_CASE("TcpConnector establishes a loopback connection") {
    asio::io_context io_context;
    asio::ip::tcp::acceptor acceptor{io_context,
                                     asio::ip::tcp::endpoint{asio::ip::address_v4::loopback(), 0}};
    bool accepted = false;
    acceptor.async_accept(
        [&accepted](const std::error_code& error, asio::ip::tcp::socket) { accepted = !error; });

    bool completed = false;
    std::error_code result_error;
    bool socket_open = false;
    const auto connector = std::make_shared<steam_tunnel::TcpConnector>(io_context);
    connector->connect("127.0.0.1", acceptor.local_endpoint().port(), std::chrono::seconds{2},
                       [&](steam_tunnel::TcpConnectResult result) {
                           completed = true;
                           result_error = result.error;
                           socket_open = result.socket && result.socket->is_open();
                       });

    io_context.run();

    REQUIRE(completed);
    REQUIRE_FALSE(result_error);
    REQUIRE(socket_open);
    REQUIRE(accepted);
}
