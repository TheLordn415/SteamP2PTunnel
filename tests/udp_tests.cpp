#include "steam_tunnel/udp_forwarder.hpp"

#include <asio/buffer.hpp>
#include <asio/io_context.hpp>
#include <asio/ip/address.hpp>
#include <asio/ip/udp.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

std::uint16_t available_udp_port(asio::io_context& io_context) {
    asio::ip::udp::socket reservation{
        io_context, asio::ip::udp::endpoint{asio::ip::address_v4::loopback(), 0}};
    return reservation.local_endpoint().port();
}

asio::ip::udp::endpoint loopback_endpoint(const std::uint16_t port) {
    return {asio::ip::address_v4::loopback(), port};
}

} // namespace

TEST_CASE("Client UDP endpoint preserves datagram boundaries and sends replies") {
    asio::io_context io_context;
    const std::uint16_t port = available_udp_port(io_context);
    auto forwarder = std::make_shared<steam_tunnel::UdpForwarder>(io_context);
    std::vector<std::vector<std::byte>> received;
    REQUIRE(forwarder->start_client(
                "127.0.0.1", port, std::chrono::seconds{2},
                [&](const std::span<const std::byte> datagram) {
                    received.emplace_back(datagram.begin(), datagram.end());
                }) == port);

    const std::array<std::byte, 1> premature_reply{std::byte{0xff}};
    REQUIRE(forwarder->try_send(premature_reply) == steam_tunnel::UdpDropReason::local_unavailable);

    asio::ip::udp::socket sender{
        io_context, asio::ip::udp::endpoint{asio::ip::address_v4::loopback(), 0}};
    const std::array<std::byte, 4> first{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}};
    const std::array<std::byte, 1> second{std::byte{9}};
    sender.send_to(asio::buffer(first), loopback_endpoint(port));
    sender.send_to(asio::buffer(second), loopback_endpoint(port));
    io_context.run_for(std::chrono::milliseconds{40});

    REQUIRE(received.size() == 2U);
    REQUIRE(received[0] == std::vector<std::byte>{first.begin(), first.end()});
    REQUIRE(received[1] == std::vector<std::byte>{second.begin(), second.end()});

    const std::vector<std::byte> empty;
    sender.send_to(asio::buffer(empty), loopback_endpoint(port));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{40});
    REQUIRE(received.size() == 3U);
    REQUIRE(received.back().empty());

    const std::vector<std::byte> maximum(
        steam_tunnel::TunnelProtocol::max_udp_datagram_payload_size, std::byte{0x5a});
    sender.send_to(asio::buffer(maximum), loopback_endpoint(port));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{80});
    REQUIRE(received.size() == 4U);
    REQUIRE(received.back() == maximum);

    const std::array<std::byte, 3> reply{std::byte{7}, std::byte{8}, std::byte{9}};
    REQUIRE_FALSE(forwarder->try_send(reply));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{40});
    std::array<std::byte, 3> reply_buffer{};
    asio::ip::udp::endpoint reply_source;
    REQUIRE(sender.receive_from(asio::buffer(reply_buffer), reply_source) == reply.size());
    REQUIRE(reply_buffer == reply);
    REQUIRE(forwarder->statistics().dropped_datagrams == 1U);

    forwarder->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{10});
}

TEST_CASE("Client UDP endpoint rejects another sender until the idle timeout") {
    asio::io_context io_context;
    const std::uint16_t port = available_udp_port(io_context);
    auto forwarder = std::make_shared<steam_tunnel::UdpForwarder>(io_context);
    std::size_t accepted{};
    std::size_t reported_drops{};
    REQUIRE(forwarder->start_client(
                "127.0.0.1", port, std::chrono::seconds{1},
                [&](std::span<const std::byte>) { ++accepted; }, {},
                [&](steam_tunnel::UdpDropReason reason) {
                    REQUIRE(reason == steam_tunnel::UdpDropReason::local_foreign_endpoint);
                    ++reported_drops;
                }) == port);
    asio::ip::udp::socket first{
        io_context, asio::ip::udp::endpoint{asio::ip::address_v4::loopback(), 0}};
    asio::ip::udp::socket second{
        io_context, asio::ip::udp::endpoint{asio::ip::address_v4::loopback(), 0}};
    const std::array<std::byte, 1> payload{std::byte{1}};

    first.send_to(asio::buffer(payload), loopback_endpoint(port));
    second.send_to(asio::buffer(payload), loopback_endpoint(port));
    io_context.run_for(std::chrono::milliseconds{40});
    REQUIRE(accepted == 1U);
    REQUIRE(forwarder->statistics().dropped_datagrams == 1U);
    REQUIRE(reported_drops == 1U);

    std::this_thread::sleep_for(std::chrono::milliseconds{1050});
    second.send_to(asio::buffer(payload), loopback_endpoint(port));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{40});
    REQUIRE(accepted == 2U);

    forwarder->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{10});
}

TEST_CASE("Connected Host UDP forwarder exchanges a datagram with its target") {
    asio::io_context io_context;
    asio::ip::udp::socket target{
        io_context, asio::ip::udp::endpoint{asio::ip::address_v4::loopback(), 0}};
    std::array<std::byte, 64> target_buffer{};
    asio::ip::udp::endpoint source;
    target.async_receive_from(
        asio::buffer(target_buffer), source,
        [&](const std::error_code& error, const std::size_t size) {
            if (!error) {
                target.async_send_to(asio::buffer(target_buffer.data(), size), source,
                                     [](const std::error_code&, std::size_t) {});
            }
        });

    auto forwarder = std::make_shared<steam_tunnel::UdpForwarder>(io_context);
    std::error_code ready_error = asio::error::would_block;
    std::vector<std::byte> response;
    forwarder->start_host(
        "127.0.0.1", target.local_endpoint().port(),
        [&](const std::span<const std::byte> datagram) {
            response.assign(datagram.begin(), datagram.end());
        },
        [&](const std::error_code& error) { ready_error = error; });
    io_context.run_for(std::chrono::milliseconds{40});
    REQUIRE_FALSE(ready_error);

    const std::array<std::byte, 5> payload{std::byte{1}, std::byte{3}, std::byte{5}, std::byte{7},
                                           std::byte{9}};
    REQUIRE_FALSE(forwarder->try_send(payload));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{80});
    REQUIRE(response == std::vector<std::byte>{payload.begin(), payload.end()});

    forwarder->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{10});
}

TEST_CASE("UDP forwards a short burst before rejecting packets beyond its local capacity") {
    using namespace std::chrono_literals;
    asio::io_context io;
    asio::ip::udp::socket target{io, loopback_endpoint(0)};
    auto forwarder = std::make_shared<steam_tunnel::UdpForwarder>(io);
    bool ready{};
    forwarder->start_host(
        "127.0.0.1", target.local_endpoint().port(), [](std::span<const std::byte>) {},
        [&](const std::error_code& error) { ready = !error; });
    io.run_for(30ms);
    REQUIRE(ready);

    std::vector<std::byte> delivered;
    std::size_t write_timings{};
    for (unsigned index = 0; index < 8; ++index) {
        const std::array payload{static_cast<std::byte>(index)};
        REQUIRE_FALSE(forwarder->try_send(
            payload, [&, index](auto started, auto finished, std::size_t outstanding) {
                CHECK(finished >= started);
                CHECK(outstanding == index + 1U);
                ++write_timings;
            }));
    }
    const std::array payload{std::byte{42}};
    CHECK(forwarder->try_send(payload) == steam_tunnel::UdpDropReason::local_queue_full);

    io.restart();
    io.run_for(30ms);
    CHECK(forwarder->statistics().sent_datagrams == 8);
    CHECK(write_timings == 8);
    CHECK_FALSE(forwarder->try_send(payload));
    io.restart();
    io.run_for(30ms);
    CHECK(forwarder->statistics().sent_datagrams == 9);
    CHECK(forwarder->statistics().dropped_datagrams == 1);
    target.non_blocking(true);
    for (unsigned index = 0; index < 9; ++index) {
        std::error_code error;
        std::array<std::byte, 1> received{};
        asio::ip::udp::endpoint source;
        CHECK(target.receive_from(asio::buffer(received), source, 0, error) == 1);
        REQUIRE_FALSE(error);
        delivered.push_back(received.front());
    }
    CHECK(delivered == std::vector<std::byte>{std::byte{0}, std::byte{1}, std::byte{2},
                                              std::byte{3}, std::byte{4}, std::byte{5},
                                              std::byte{6}, std::byte{7}, std::byte{42}});
    REQUIRE_FALSE(forwarder->try_send(payload));
    forwarder->stop();
    io.restart();
    io.run();
    CHECK(forwarder->statistics().sent_datagrams == 9);
    CHECK(forwarder->try_send(payload) == steam_tunnel::UdpDropReason::local_unavailable);
}

TEST_CASE("Host UDP preparation reports an invalid target without becoming active") {
    asio::io_context io_context;
    auto forwarder = std::make_shared<steam_tunnel::UdpForwarder>(io_context);
    std::error_code ready_error;
    bool completed = false;
    forwarder->start_host(
        "256.256.256.256", 12345, [](std::span<const std::byte>) {},
        [&](const std::error_code& error) {
            completed = true;
            ready_error = error;
        });
    io_context.run_for(std::chrono::milliseconds{200});

    REQUIRE(completed);
    REQUIRE(ready_error);
    REQUIRE_FALSE(forwarder->running());
}
