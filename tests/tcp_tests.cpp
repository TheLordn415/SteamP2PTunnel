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
#include <stdexcept>
#include <vector>

namespace {

std::uint16_t
reserve_consecutive_ports(asio::io_context& io_context,
                          std::vector<std::unique_ptr<asio::ip::tcp::acceptor>>& blockers,
                          const std::size_t count) {
    for (std::uint32_t first = 30000U; first + count < 60000U; ++first) {
        blockers.clear();
        for (std::size_t offset = 0; offset < count; ++offset) {
            auto acceptor = std::make_unique<asio::ip::tcp::acceptor>(io_context);
            std::error_code error;
            acceptor->open(asio::ip::tcp::v4(), error);
            if (!error) {
                acceptor->bind(asio::ip::tcp::endpoint{asio::ip::address_v4::loopback(),
                                                       static_cast<std::uint16_t>(first + offset)},
                               error);
            }
            if (error) {
                blockers.clear();
                break;
            }
            blockers.push_back(std::move(acceptor));
        }
        if (blockers.size() == count) {
            return static_cast<std::uint16_t>(first);
        }
    }
    throw std::runtime_error("Cannot reserve consecutive loopback ports for a test");
}

} // namespace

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

TEST_CASE("TcpServer skips occupied ports and rejects a fully occupied range") {
    asio::io_context io_context;
    std::vector<std::unique_ptr<asio::ip::tcp::acceptor>> blockers;
    const std::uint16_t first = reserve_consecutive_ports(io_context, blockers, 2U);

    blockers.back()->close();
    blockers.pop_back();
    const auto scanning_server = std::make_shared<steam_tunnel::TcpServer>(io_context);
    REQUIRE(scanning_server->start("127.0.0.1", first, static_cast<std::uint16_t>(first + 1U),
                                   std::nullopt, [](asio::ip::tcp::socket) {}) == first + 1U);
    scanning_server->stop();
    io_context.run_for(std::chrono::milliseconds{20});

    io_context.restart();
    blockers.clear();
    const std::uint16_t occupied_first = reserve_consecutive_ports(io_context, blockers, 2U);
    const auto blocked_server = std::make_shared<steam_tunnel::TcpServer>(io_context);
    REQUIRE_THROWS_AS(blocked_server->start("127.0.0.1", occupied_first,
                                            static_cast<std::uint16_t>(occupied_first + 1U),
                                            std::nullopt, [](asio::ip::tcp::socket) {}),
                      steam_tunnel::TcpServerError);
}

TEST_CASE("TcpServer accepts sequential and simultaneous local clients") {
    asio::io_context io_context;
    std::size_t accepted = 0U;
    const auto server = std::make_shared<steam_tunnel::TcpServer>(io_context);
    const std::uint16_t port =
        server->start("127.0.0.1", 30000U, 60000U, std::nullopt,
                      [&](asio::ip::tcp::socket socket) {
                          asio::ip::tcp::no_delay no_delay;
                          socket.get_option(no_delay);
                          CHECK(no_delay.value());
                          ++accepted;
                      });
    const asio::ip::tcp::endpoint endpoint{asio::ip::address_v4::loopback(), port};

    asio::ip::tcp::socket first{io_context};
    first.connect(endpoint);
    io_context.run_for(std::chrono::milliseconds{20});
    REQUIRE(accepted == 1U);

    io_context.restart();
    std::vector<asio::ip::tcp::socket> clients;
    for (std::size_t index = 0; index < 3U; ++index) {
        clients.emplace_back(io_context);
        clients.back().connect(endpoint);
    }
    io_context.run_for(std::chrono::milliseconds{50});
    REQUIRE(accepted == 4U);

    server->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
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
                           if (socket_open) {
                               asio::ip::tcp::no_delay no_delay;
                               result.socket->get_option(no_delay);
                               CHECK(no_delay.value());
                           }
                       });

    io_context.run();

    REQUIRE(completed);
    REQUIRE_FALSE(result_error);
    REQUIRE(socket_open);
    REQUIRE(accepted);
}

TEST_CASE("TcpConnector reports an unavailable destination") {
    asio::io_context io_context;
    asio::ip::tcp::acceptor reservation{
        io_context, asio::ip::tcp::endpoint{asio::ip::address_v4::loopback(), 0}};
    const std::uint16_t unavailable_port = reservation.local_endpoint().port();
    reservation.close();

    bool completed = false;
    std::error_code result_error;
    const auto connector = std::make_shared<steam_tunnel::TcpConnector>(io_context);
    connector->connect("127.0.0.1", unavailable_port, std::chrono::milliseconds{100},
                       [&](steam_tunnel::TcpConnectResult result) {
                           completed = true;
                           result_error = result.error;
                       });
    io_context.run();

    REQUIRE(completed);
    REQUIRE(result_error);
}
