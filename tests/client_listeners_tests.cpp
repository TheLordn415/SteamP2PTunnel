#include "steam_tunnel/client_listeners.hpp"

#include <asio/buffer.hpp>
#include <asio/io_context.hpp>
#include <asio/ip/address.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/ip/udp.hpp>
#include <asio/read.hpp>
#include <asio/write.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace {

bool both_available(asio::io_context& io_context, const std::uint16_t port) {
    std::error_code error;
    asio::ip::tcp::acceptor tcp{io_context};
    tcp.open(asio::ip::tcp::v4(), error);
    if (!error) {
        tcp.bind({asio::ip::address_v4::loopback(), port}, error);
    }
    if (error) {
        return false;
    }
    asio::ip::udp::socket udp{io_context};
    udp.open(asio::ip::udp::v4(), error);
    if (!error) {
        udp.bind({asio::ip::address_v4::loopback(), port}, error);
    }
    return !error;
}

std::uint16_t find_available_pair(asio::io_context& io_context) {
    for (std::uint32_t port = 30000U; port < 50000U; ++port) {
        if (both_available(io_context, static_cast<std::uint16_t>(port)) &&
            both_available(io_context, static_cast<std::uint16_t>(port + 1U))) {
            return static_cast<std::uint16_t>(port);
        }
    }
    throw std::runtime_error("No consecutive TCP/UDP test ports are available");
}

steam_tunnel::ClientListenerOptions both_options(const std::uint16_t first,
                                                  const std::uint16_t last) {
    return {
        .connection_type = steam_tunnel::ConnectionType::both,
        .bind_host = "127.0.0.1",
        .range_start = first,
        .range_end = last,
        .udp_endpoint_idle_timeout = std::chrono::seconds{2},
    };
}

} // namespace

TEST_CASE("Combined listeners bind TCP and UDP to one numeric port") {
    asio::io_context io_context;
    const std::uint16_t port = find_available_pair(io_context);
    auto listeners = std::make_shared<steam_tunnel::ClientListeners>(io_context);
    std::shared_ptr<asio::ip::tcp::socket> accepted;
    std::array<std::byte, 16> tcp_buffer{};
    const auto tcp_handler = [&](asio::ip::tcp::socket socket) {
        accepted = std::make_shared<asio::ip::tcp::socket>(std::move(socket));
        accepted->async_read_some(
            asio::buffer(tcp_buffer),
            [&, accepted](const std::error_code& error, const std::size_t size) {
                if (!error) {
                    asio::async_write(*accepted, asio::buffer(tcp_buffer.data(), size),
                                      [accepted](const std::error_code&, std::size_t) {});
                }
            });
    };
    const auto udp_handler = [listeners](const std::span<const std::byte> datagram) {
        static_cast<void>(listeners->try_send_udp(datagram));
    };
    steam_tunnel::ClientListenerOptions options = both_options(port, port);
    options.port_override = port;
    REQUIRE(listeners->start(options, tcp_handler, udp_handler) == port);
    REQUIRE(listeners->tcp_running());
    REQUIRE(listeners->udp_running());

    asio::ip::tcp::socket tcp_client{io_context};
    tcp_client.connect({asio::ip::address_v4::loopback(), port});
    asio::ip::udp::socket udp_client{
        io_context, asio::ip::udp::endpoint{asio::ip::address_v4::loopback(), 0}};
    const std::array<std::byte, 3> tcp_payload{std::byte{1}, std::byte{2}, std::byte{3}};
    const std::array<std::byte, 2> udp_payload{std::byte{4}, std::byte{5}};
    asio::write(tcp_client, asio::buffer(tcp_payload));
    udp_client.send_to(asio::buffer(udp_payload),
                       {asio::ip::address_v4::loopback(), port});
    io_context.run_for(std::chrono::milliseconds{100});

    std::array<std::byte, tcp_payload.size()> tcp_reply{};
    std::array<std::byte, udp_payload.size()> udp_reply{};
    asio::ip::udp::endpoint udp_source;
    REQUIRE(asio::read(tcp_client, asio::buffer(tcp_reply)) == tcp_payload.size());
    REQUIRE(udp_client.receive_from(asio::buffer(udp_reply), udp_source) == udp_payload.size());
    REQUIRE(tcp_reply == tcp_payload);
    REQUIRE(udp_reply == udp_payload);

    listeners->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}

TEST_CASE("Combined listener scan rolls back a partial bind and tries the next port") {
    asio::io_context io_context;
    const std::uint16_t first = find_available_pair(io_context);
    asio::ip::udp::socket occupied_udp{
        io_context, asio::ip::udp::endpoint{asio::ip::address_v4::loopback(), first}};
    auto listeners = std::make_shared<steam_tunnel::ClientListeners>(io_context);
    REQUIRE(listeners->start(both_options(first, static_cast<std::uint16_t>(first + 1U)),
                             [](asio::ip::tcp::socket) {},
                             [](std::span<const std::byte>) {}) == first + 1U);
    REQUIRE(listeners->port() == first + 1U);

    io_context.run_for(std::chrono::milliseconds{30});
    asio::ip::tcp::acceptor rollback_probe{
        io_context, asio::ip::tcp::endpoint{asio::ip::address_v4::loopback(), first}};
    REQUIRE(rollback_probe.is_open());

    listeners->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}

TEST_CASE("Combined explicit port failure releases the successful half of the bind") {
    asio::io_context io_context;
    const std::uint16_t port = find_available_pair(io_context);
    asio::ip::udp::socket occupied_udp{
        io_context, asio::ip::udp::endpoint{asio::ip::address_v4::loopback(), port}};
    auto listeners = std::make_shared<steam_tunnel::ClientListeners>(io_context);
    steam_tunnel::ClientListenerOptions options = both_options(port, port);
    options.port_override = port;
    REQUIRE_THROWS_AS(listeners->start(options, [](asio::ip::tcp::socket) {},
                                       [](std::span<const std::byte>) {}),
                      steam_tunnel::ClientListenersError);

    io_context.run_for(std::chrono::milliseconds{30});
    asio::ip::tcp::acceptor rollback_probe{
        io_context, asio::ip::tcp::endpoint{asio::ip::address_v4::loopback(), port}};
    REQUIRE(rollback_probe.is_open());
}
