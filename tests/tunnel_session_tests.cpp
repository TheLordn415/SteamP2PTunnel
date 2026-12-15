#include "steam_tunnel/tunnel_session.hpp"

#include <asio/io_context.hpp>
#include <asio/ip/address.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/ip/udp.hpp>
#include <asio/read.hpp>
#include <asio/write.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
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

void accept_client_peer(const std::shared_ptr<steam_tunnel::TunnelSession>& session,
                        asio::io_context& io_context) {
    io_context.run_for(std::chrono::milliseconds{10});
    session->receive_wire_message(
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::TunnelProtocol::make_result(
            steam_tunnel::FrameType::session_open_response, 0U,
            steam_tunnel::ResultMessage{.result_code = 0U, .message = {}})));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{10});
}

} // namespace

TEST_CASE("Client session emits a validated peer handshake before local TCP connection") {
    asio::io_context io_context;
    std::vector<std::vector<std::byte>> sent_messages;
    bool transport_closed = false;
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, client_options(),
        [&](const std::span<const std::byte> message, steam_tunnel::DeliveryMode) {
            sent_messages.emplace_back(message.begin(), message.end());
            return steam_tunnel::SendOutcome::queued;
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [&](int, std::string) { transport_closed = true; });
    session->start();

    io_context.run_for(std::chrono::milliseconds{20});

    REQUIRE_FALSE(sent_messages.empty());
    const steam_tunnel::Frame handshake =
        steam_tunnel::TunnelProtocol::deserialize(sent_messages.front());
    constexpr steam_tunnel::SemanticVersion expected_version{steam_tunnel::application_version_major,
                                                            steam_tunnel::application_version_minor,
                                                            steam_tunnel::application_version_patch};
    REQUIRE(handshake.type == steam_tunnel::FrameType::session_open);
    REQUIRE(steam_tunnel::TunnelProtocol::parse_session_open(handshake).application_version ==
            expected_version);
    REQUIRE_FALSE(transport_closed);

    session->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}

TEST_CASE("Short idle timeouts keep responsive peers alive and still close silent peers") {
    asio::io_context io;
    auto options = client_options();
    options.handshake_timeout = std::chrono::seconds{1};
    options.idle_timeout = std::chrono::seconds{1};
    std::weak_ptr<steam_tunnel::TunnelSession> peer;
    bool respond = true;
    bool closed{};
    std::size_t pings{};
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io, options,
        [&](const std::span<const std::byte> wire, steam_tunnel::DeliveryMode) {
            const auto frame = steam_tunnel::TunnelProtocol::deserialize(wire);
            if (frame.type == steam_tunnel::FrameType::ping) {
                ++pings;
                if (respond) {
                    if (const auto current = peer.lock())
                        current->receive_wire_message(steam_tunnel::TunnelProtocol::serialize(
                            steam_tunnel::TunnelProtocol::make_heartbeat(
                                steam_tunnel::FrameType::pong,
                                steam_tunnel::TunnelProtocol::parse_heartbeat(frame))));
                }
            }
            return steam_tunnel::SendOutcome::queued;
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [&](int, std::string) { closed = true; });
    peer = session;
    session->start();
    accept_client_peer(session, io);
    io.restart();
    io.run_for(std::chrono::milliseconds{2300});
    REQUIRE(pings >= 2);
    REQUIRE_FALSE(closed);
    REQUIRE(session->state() != steam_tunnel::SessionState::stopped);
    respond = false;
    io.restart();
    io.run_for(std::chrono::milliseconds{1300});
    REQUIRE(closed);
    REQUIRE(session->state() == steam_tunnel::SessionState::stopped);
}

TEST_CASE("Client UDP datagrams use unreliable no-delay delivery and preserve drops") {
    asio::io_context io_context;
    steam_tunnel::TunnelSessionOptions options = client_options();
    options.connection_type = steam_tunnel::ConnectionType::udp;
    std::vector<std::pair<std::vector<std::byte>, steam_tunnel::DeliveryMode>> sent_messages;
    bool transport_closed = false;
    bool drop_udp = false;
    steam_tunnel::SendQueueStatus queue;
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, options,
        [&](const std::span<const std::byte> message, const steam_tunnel::DeliveryMode mode) {
            sent_messages.emplace_back(std::vector<std::byte>{message.begin(), message.end()},
                                       mode);
            return drop_udp && mode == steam_tunnel::DeliveryMode::unreliable_no_delay
                       ? steam_tunnel::SendOutcome::dropped
                       : steam_tunnel::SendOutcome::queued;
        },
        [&](steam_tunnel::DeliveryMode) { return queue; },
        [&](int, std::string) { transport_closed = true; });
    session->start();
    accept_client_peer(session, io_context);
    session->set_latency_diagnostics(true);

    const std::vector<std::byte> payload{std::byte{0x01}, std::byte{0x02}, std::byte{0x03}};
    session->receive_local_udp_datagram(payload);
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
    REQUIRE(sent_messages.size() == 2U);
    REQUIRE(sent_messages.back().second == steam_tunnel::DeliveryMode::unreliable_no_delay);
    const steam_tunnel::Frame datagram =
        steam_tunnel::TunnelProtocol::deserialize(sent_messages.back().first);
    REQUIRE(datagram.type == steam_tunnel::FrameType::udp_datagram);
    REQUIRE(datagram.payload == payload);
    REQUIRE(session->statistics().udp_to_steam_datagrams == 1U);

    drop_udp = true;
    session->receive_local_udp_datagram({});
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
    REQUIRE(session->statistics().udp_dropped_datagrams == 1U);
    queue.pending_bytes = options.queue_limit_bytes;
    session->receive_local_udp_datagram(payload);
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
    const auto stats = session->take_udp_latency_samples();
    CHECK(stats.tx_datagrams == 1);
    CHECK(stats.tx_bytes == payload.size());
    CHECK(stats.local_to_steam.count == 1);
    CHECK(stats.drops[static_cast<std::size_t>(steam_tunnel::UdpDropReason::steam_rejected)] == 1);
    CHECK(stats.drops[static_cast<std::size_t>(steam_tunnel::UdpDropReason::steam_queue_limit)] ==
          1);
    CHECK(sent_messages.size() == 3);
    CHECK(session->statistics().udp_dropped_datagrams == 2);
    REQUIRE_FALSE(transport_closed);
    REQUIRE(session->state() != steam_tunnel::SessionState::stopped);

    session->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}

TEST_CASE("UDP avoids the Steam send queue when its estimated wait reaches 50 ms") {
    using namespace std::chrono_literals;
    using steam_tunnel::UdpDropReason;
    asio::io_context io;
    auto options = client_options();
    options.connection_type = steam_tunnel::ConnectionType::both;
    steam_tunnel::SendQueueStatus queue;
    const steam_tunnel::SendQueueStatus tcp_queue{.pending_bytes = options.queue_limit_bytes,
                                                  .estimated_wait = 200ms};
    std::size_t submitted{};
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io, options,
        [&](std::span<const std::byte>, steam_tunnel::DeliveryMode mode) {
            if (mode == steam_tunnel::DeliveryMode::unreliable_no_delay)
                ++submitted;
            return steam_tunnel::SendOutcome::queued;
        },
        [&](steam_tunnel::DeliveryMode mode) {
            return mode == steam_tunnel::DeliveryMode::unreliable_no_delay ? queue : tcp_queue;
        },
        [](int, std::string) {});
    session->start();
    accept_client_peer(session, io);
    session->set_latency_diagnostics(true);

    const auto send_datagram = [&] {
        const std::array payload{std::byte{0x01}};
        session->receive_local_udp_datagram(payload);
        io.restart();
        io.poll();
    };

    queue.estimated_wait = 50ms;
    send_datagram();
    CHECK(submitted == 0);

    queue = {.pending_bytes = 5000, .rate_bytes_per_second = 100000, .estimated_wait = 20ms};
    send_datagram();
    CHECK(submitted == 0);

    queue = {.pending_bytes = 4900, .unacked_bytes = 80000, .rate_bytes_per_second = 100000};
    send_datagram();
    CHECK(submitted == 1);

    // In BOTH the session must inspect the UDP lane even when the TCP queue is full.
    // The lane still has its own byte and time limits.
    queue = {.pending_bytes = steam_tunnel::udp_lane_queue_limit(options.queue_limit_bytes),
             .estimated_wait = 0ms,
             .dedicated_udp_lane = true};
    send_datagram();
    CHECK(submitted == 1);

    queue.pending_bytes = 0;
    queue.estimated_wait = 50ms;
    send_datagram();
    CHECK(submitted == 1);

    queue.estimated_wait = 1ms;
    send_datagram();
    CHECK(submitted == 2);
    const auto stats = session->take_udp_latency_samples();
    CHECK(stats.drops[static_cast<std::size_t>(UdpDropReason::steam_queue_delay)] == 3);
    CHECK(stats.drops[static_cast<std::size_t>(UdpDropReason::steam_queue_limit)] == 1);
    CHECK(session->statistics().udp_dropped_datagrams == 4);

    session->stop();
    io.restart();
    io.poll();
}

TEST_CASE("An early datagram does not interrupt a combined client handshake") {
    asio::io_context io;
    auto options = client_options();
    options.connection_type = steam_tunnel::ConnectionType::both;
    bool ready{};
    bool closed{};
    std::size_t delivered{};
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io, options,
        [](std::span<const std::byte>, steam_tunnel::DeliveryMode) {
            return steam_tunnel::SendOutcome::queued;
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [&](int, std::string) { closed = true; }, steam_tunnel::TunnelSession::StateHandler{},
        [&] { ready = true; },
        [&](std::span<const std::byte>, steam_tunnel::UdpForwarder::WriteTimingHandler) {
            ++delivered;
            return std::nullopt;
        });
    session->start();
    const auto datagram = steam_tunnel::TunnelProtocol::serialize(steam_tunnel::Frame{
        .type = steam_tunnel::FrameType::udp_datagram,
        .channel_id = steam_tunnel::TunnelProtocol::udp_channel_id,
        .payload = {std::byte{0x01}},
    });
    session->receive_wire_message(datagram);
    accept_client_peer(session, io);
    CHECK(ready);
    CHECK_FALSE(closed);
    CHECK(delivered == 0);
    CHECK(session->statistics().udp_dropped_datagrams == 1);

    session->receive_wire_message(datagram);
    io.restart();
    io.poll();
    CHECK(delivered == 1);

    session->stop();
    io.restart();
    io.poll();
}

TEST_CASE("Closing the TCP channel leaves UDP active in a combined session") {
    asio::io_context io_context;
    steam_tunnel::TunnelSessionOptions options = client_options();
    options.connection_type = steam_tunnel::ConnectionType::both;
    std::vector<std::vector<std::byte>> sent_messages;
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, options,
        [&](const std::span<const std::byte> message, steam_tunnel::DeliveryMode) {
            sent_messages.emplace_back(message.begin(), message.end());
            return steam_tunnel::SendOutcome::queued;
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [](int, std::string) {});
    session->start();
    accept_client_peer(session, io_context);

    auto [local_socket, local_peer] = make_socket_pair(io_context);
    REQUIRE(session->try_attach_client_socket(std::move(local_socket)));
    io_context.run_for(std::chrono::milliseconds{10});
    session->receive_wire_message(
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::TunnelProtocol::make_result(
            steam_tunnel::FrameType::tcp_open_response, 1U,
            steam_tunnel::ResultMessage{.result_code = 0U, .message = {}})));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{10});
    REQUIRE(session->state() == steam_tunnel::SessionState::active);

    session->receive_wire_message(
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::TunnelProtocol::make_tcp_close(
            1U, steam_tunnel::CloseMessage{.code = 0U, .message = "TCP finished"})));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{10});
    REQUIRE(session->state() == steam_tunnel::SessionState::waiting);

    const std::array<std::byte, 2> datagram{std::byte{0xaa}, std::byte{0xbb}};
    session->receive_local_udp_datagram(datagram);
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
    REQUIRE(session->state() == steam_tunnel::SessionState::active);
    REQUIRE(steam_tunnel::TunnelProtocol::deserialize(sent_messages.back()).type ==
            steam_tunnel::FrameType::udp_datagram);
    REQUIRE(session->statistics().udp_to_steam_datagrams == 1U);
    static_cast<void>(local_peer);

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
        [&](const std::span<const std::byte> message, steam_tunnel::DeliveryMode) {
            sent_messages.emplace_back(message.begin(), message.end());
            return steam_tunnel::SendOutcome::queued;
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [&](int, std::string) { transport_closed = true; });
    session->start();

    steam_tunnel::SessionOpenRequest request{
        .application_version = options.application_version,
        .connection_type = steam_tunnel::ConnectionType::tcp,
        .session_nonce = {},
    };
    const std::vector<std::byte> wire = steam_tunnel::TunnelProtocol::serialize(
        steam_tunnel::TunnelProtocol::make_session_open(request));
    session->receive_wire_message(wire);
    io_context.run_for(std::chrono::milliseconds{20});

    REQUIRE(transport_closed);
    REQUIRE(session->state() == steam_tunnel::SessionState::stopped);
    REQUIRE_FALSE(sent_messages.empty());
    const steam_tunnel::Frame response =
        steam_tunnel::TunnelProtocol::deserialize(sent_messages.front());
    REQUIRE(response.type == steam_tunnel::FrameType::session_open_response);
}

TEST_CASE("Host session opens an independent target TCP server connection") {
    asio::io_context io_context;
    asio::ip::tcp::acceptor target_server{
        io_context, asio::ip::tcp::endpoint{asio::ip::address_v4::loopback(), 0}};
    bool backend_connected = false;
    std::optional<asio::ip::tcp::socket> backend_socket;
    target_server.async_accept([&](const std::error_code& error, asio::ip::tcp::socket socket) {
        backend_connected = !error;
        if (!error) {
            backend_socket.emplace(std::move(socket));
        }
    });

    steam_tunnel::TunnelSessionOptions options = client_options();
    options.role = steam_tunnel::SessionRole::host;
    options.target_port = target_server.local_endpoint().port();
    std::vector<std::vector<std::byte>> sent_messages;
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, options,
        [&](const std::span<const std::byte> message, steam_tunnel::DeliveryMode) {
            sent_messages.emplace_back(message.begin(), message.end());
            return steam_tunnel::SendOutcome::queued;
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [](int, std::string) {});
    session->start();

    const steam_tunnel::SessionOpenRequest request{
        .application_version = options.application_version,
        .connection_type = steam_tunnel::ConnectionType::tcp,
        .session_nonce = options.session_nonce,
    };
    const std::vector<std::byte> wire = steam_tunnel::TunnelProtocol::serialize(
        steam_tunnel::TunnelProtocol::make_session_open(request));
    session->receive_wire_message(wire);
    session->receive_wire_message(
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::TunnelProtocol::make_tcp_open(1U)));
    io_context.run_for(std::chrono::milliseconds{100});

    REQUIRE(backend_connected);
    REQUIRE(session->state() == steam_tunnel::SessionState::active);
    REQUIRE_FALSE(sent_messages.empty());
    const steam_tunnel::Frame response =
        steam_tunnel::TunnelProtocol::deserialize(sent_messages.back());
    REQUIRE(response.type == steam_tunnel::FrameType::tcp_open_response);
    REQUIRE(response.channel_id == 1U);
    REQUIRE(steam_tunnel::TunnelProtocol::parse_result(response).result_code == 0U);

    session->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}

TEST_CASE("Host session returns to waiting when target TCP server is unavailable") {
    asio::io_context io_context;
    asio::ip::tcp::acceptor reservation{
        io_context, asio::ip::tcp::endpoint{asio::ip::address_v4::loopback(), 0}};
    const std::uint16_t unavailable_port = reservation.local_endpoint().port();
    reservation.close();

    steam_tunnel::TunnelSessionOptions options = client_options();
    options.role = steam_tunnel::SessionRole::host;
    options.target_port = unavailable_port;
    options.handshake_timeout = std::chrono::seconds{1};
    std::vector<std::vector<std::byte>> sent_messages;
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, options,
        [&](const std::span<const std::byte> message, steam_tunnel::DeliveryMode) {
            sent_messages.emplace_back(message.begin(), message.end());
            return steam_tunnel::SendOutcome::queued;
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [](int, std::string) {});
    session->start();

    const steam_tunnel::SessionOpenRequest request{
        .application_version = options.application_version,
        .connection_type = steam_tunnel::ConnectionType::tcp,
        .session_nonce = options.session_nonce,
    };
    session->receive_wire_message(steam_tunnel::TunnelProtocol::serialize(
        steam_tunnel::TunnelProtocol::make_session_open(request)));
    session->receive_wire_message(
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::TunnelProtocol::make_tcp_open(1U)));
    io_context.run_for(std::chrono::milliseconds{1200});

    REQUIRE(session->state() == steam_tunnel::SessionState::waiting);
    REQUIRE_FALSE(sent_messages.empty());
    const steam_tunnel::Frame response =
        steam_tunnel::TunnelProtocol::deserialize(sent_messages.back());
    REQUIRE(response.type == steam_tunnel::FrameType::tcp_open_response);
    REQUIRE(steam_tunnel::TunnelProtocol::parse_result(response).result_code == 2U);

    session->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}

TEST_CASE("Two Host sessions connect to target TCP server independently") {
    asio::io_context io_context;
    asio::ip::tcp::acceptor target_server{
        io_context, asio::ip::tcp::endpoint{asio::ip::address_v4::loopback(), 0}};
    std::vector<asio::ip::tcp::socket> backend_sockets;
    std::function<void()> accept_next;
    accept_next = [&] {
        target_server.async_accept([&](const std::error_code& error, asio::ip::tcp::socket socket) {
            if (!error) {
                backend_sockets.push_back(std::move(socket));
                if (backend_sockets.size() < 2U) {
                    accept_next();
                }
            }
        });
    };
    accept_next();

    steam_tunnel::TunnelSessionOptions first_options = client_options();
    first_options.role = steam_tunnel::SessionRole::host;
    first_options.target_port = target_server.local_endpoint().port();
    steam_tunnel::TunnelSessionOptions second_options = first_options;
    second_options.remote_steam_id += 1U;

    const auto make_host = [&](steam_tunnel::TunnelSessionOptions options) {
        return std::make_shared<steam_tunnel::TunnelSession>(
            io_context, std::move(options),
            [](std::span<const std::byte>, steam_tunnel::DeliveryMode) {
                return steam_tunnel::SendOutcome::queued;
            },
            [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
            [](int, std::string) {});
    };
    const auto first = make_host(first_options);
    const auto second = make_host(second_options);
    first->start();
    second->start();

    const steam_tunnel::SessionOpenRequest request{
        .application_version = first_options.application_version,
        .connection_type = steam_tunnel::ConnectionType::tcp,
        .session_nonce = first_options.session_nonce,
    };
    const std::vector<std::byte> handshake = steam_tunnel::TunnelProtocol::serialize(
        steam_tunnel::TunnelProtocol::make_session_open(request));
    first->receive_wire_message(handshake);
    second->receive_wire_message(handshake);
    first->receive_wire_message(
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::TunnelProtocol::make_tcp_open(1U)));
    second->receive_wire_message(
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::TunnelProtocol::make_tcp_open(1U)));
    io_context.run_for(std::chrono::milliseconds{100});

    REQUIRE(backend_sockets.size() == 2U);
    REQUIRE(first->state() == steam_tunnel::SessionState::active);
    REQUIRE(second->state() == steam_tunnel::SessionState::active);

    first->stop();
    second->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}

TEST_CASE("Active client session forwards bytes in both directions") {
    asio::io_context io_context;
    std::vector<std::vector<std::byte>> sent_messages;
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, client_options(),
        [&](const std::span<const std::byte> message, steam_tunnel::DeliveryMode) {
            sent_messages.emplace_back(message.begin(), message.end());
            return steam_tunnel::SendOutcome::queued;
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [](int, std::string) {});
    session->start();
    accept_client_peer(session, io_context);

    auto [local_socket, target_socket] = make_socket_pair(io_context);
    REQUIRE(session->try_attach_client_socket(std::move(local_socket)));
    io_context.run_for(std::chrono::milliseconds{10});

    constexpr std::uint32_t stream_id = 1U;
    const std::vector<std::byte> response =
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::TunnelProtocol::make_result(
            steam_tunnel::FrameType::tcp_open_response, stream_id,
            steam_tunnel::ResultMessage{.result_code = 0U, .message = {}}));
    session->receive_wire_message(response);
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{10});
    REQUIRE(session->state() == steam_tunnel::SessionState::active);

    const std::array<std::byte, 4> outbound{std::byte{0x01}, std::byte{0x02}, std::byte{0x03},
                                            std::byte{0x04}};
    asio::write(target_socket, asio::buffer(outbound));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});

    REQUIRE(sent_messages.size() >= 2U);
    const steam_tunnel::Frame outbound_frame =
        steam_tunnel::TunnelProtocol::deserialize(sent_messages.back());
    const std::vector<std::byte> expected_outbound{outbound.begin(), outbound.end()};
    REQUIRE(outbound_frame.type == steam_tunnel::FrameType::tcp_data);
    REQUIRE(outbound_frame.channel_id == stream_id);
    REQUIRE(outbound_frame.payload == expected_outbound);
    REQUIRE(session->take_tcp_latency_samples().batch_wait.count == 0);

    const std::vector<std::byte> inbound_payload{std::byte{0x10}, std::byte{0x20}, std::byte{0x30}};
    const std::vector<std::byte> inbound_wire =
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::Frame{
            .type = steam_tunnel::FrameType::tcp_data,
            .channel_id = stream_id,
            .payload = inbound_payload,
        });
    session->receive_wire_message(inbound_wire);
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});

    std::array<std::byte, 3> received{};
    asio::read(target_socket, asio::buffer(received));
    REQUIRE(std::ranges::equal(received, inbound_payload));

    const steam_tunnel::TunnelSessionStatistics statistics = session->statistics();
    REQUIRE(statistics.tcp_to_steam_bytes == outbound.size());
    REQUIRE(statistics.steam_to_tcp_bytes == inbound_payload.size());

    session->set_latency_diagnostics(true);
    asio::write(target_socket, asio::buffer(outbound));
    const auto timing = [] {
        return steam_tunnel::TransportReceiveTiming{std::chrono::steady_clock::now(),
                                                   std::chrono::milliseconds{7}};
    };
    session->receive_wire_message(inbound_wire, timing());
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{30});

    const auto measured = session->take_tcp_latency_samples();
    CHECK(measured.batch_wait.count >= 1);
    CHECK(measured.steam_receive_wait.count == 1);
    CHECK(measured.steam_receive_wait.peak == std::chrono::milliseconds{7});
    CHECK(measured.poll_to_dispatch.count == 1);
    CHECK(measured.dispatch_to_write_queue.count == 1);
    CHECK(measured.tcp_write_queue_wait.count == 1);
    CHECK(measured.write_queue_peak_bytes == inbound_payload.size());
    CHECK(measured.write_queue_peak_frames == 1);
    CHECK(measured.bytes_sent == outbound.size());
    CHECK(measured.bytes_written == inbound_payload.size());
    CHECK(measured.steam_submit.count == measured.batch_wait.count);
    CHECK(measured.poll_to_tcp_write.count == 1);
    CHECK(measured.tcp_write.count == 1);
    CHECK(measured.steam_to_tcp.peak >= std::chrono::milliseconds{7});
    CHECK(session->take_tcp_latency_samples().steam_to_tcp.count == 0);

    session->receive_wire_message(inbound_wire, timing());
    session->set_latency_diagnostics(false);
    session->set_latency_diagnostics(true);
    const auto now = std::chrono::steady_clock::now();
    using namespace std::chrono_literals;
    session->receive_wire_message(
        inbound_wire,
        steam_tunnel::TransportReceiveTiming{
            .polled_at = now - 1ms,
            .steam_receive_wait = 103ms,
        .poll = steam_tunnel::ReceivePollContext{.gap = 95ms,
                                                .call = 1ms,
                                                .clock_sample = 20us,
                                                     .messages = 8,
                                                     .previous_messages = 0,
                                                     .longest_stage = "steam_callbacks",
                                                     .longest_stage_time = 83ms},
        });
    session->receive_wire_message(
        inbound_wire,
        steam_tunnel::TransportReceiveTiming{
            .polled_at = now,
            .steam_receive_wait = 10ms,
            .poll = steam_tunnel::ReceivePollContext{.gap = 11ms, .call = 1ms, .messages = 1},
        });
    session->receive_wire_message(inbound_wire,
                                  steam_tunnel::TransportReceiveTiming{.polled_at = now});
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{30});
    const auto restarted = session->take_tcp_latency_samples();
    CHECK(restarted.tcp_write.count == 3);
    CHECK(restarted.steam_receive_wait.count == 2);
    CHECK(restarted.steam_receive_wait.total == 113ms);
    CHECK(restarted.steam_to_tcp.count == 2);
    CHECK(restarted.steam_receive_over_20ms == 1);
    CHECK(restarted.steam_receive_over_50ms == 1);
    CHECK(restarted.steam_receive_over_100ms == 1);
    CHECK(restarted.receive_peak_at == now - 1ms);
    REQUIRE(restarted.receive_peak_poll);
    CHECK(restarted.receive_peak_poll->gap == 95ms);
    CHECK(restarted.receive_peak_poll->clock_sample == 20us);
    CHECK(restarted.receive_peak_poll->previous_messages == 0);
    CHECK(restarted.receive_peak_poll->longest_stage == "steam_callbacks");

    session->set_latency_diagnostics(false);
    session->receive_wire_message(inbound_wire, timing());
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
    CHECK(session->take_tcp_latency_samples().tcp_write.count == 0);
    CHECK(session->statistics().steam_to_tcp_bytes == 7 * inbound_payload.size());
    CHECK(session->state() == steam_tunnel::SessionState::active);

    session->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}

TEST_CASE("Client session accepts a new local stream after the previous stream closes") {
    asio::io_context io_context;
    std::vector<std::vector<std::byte>> sent_messages;
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, client_options(),
        [&](const std::span<const std::byte> message, steam_tunnel::DeliveryMode) {
            sent_messages.emplace_back(message.begin(), message.end());
            return steam_tunnel::SendOutcome::queued;
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [](int, std::string) {});
    session->start();
    accept_client_peer(session, io_context);

    auto [first_local, first_target] = make_socket_pair(io_context);
    REQUIRE(session->try_attach_client_socket(std::move(first_local)));
    io_context.run_for(std::chrono::milliseconds{10});
    constexpr std::uint32_t first_stream = 1U;
    session->receive_wire_message(
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::TunnelProtocol::make_result(
            steam_tunnel::FrameType::tcp_open_response, first_stream,
            steam_tunnel::ResultMessage{.result_code = 0U, .message = {}})));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{10});
    REQUIRE(session->state() == steam_tunnel::SessionState::active);

    session->receive_wire_message(
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::TunnelProtocol::make_tcp_close(
            first_stream, steam_tunnel::CloseMessage{.code = 0, .message = "finished"})));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{10});
    REQUIRE(session->state() == steam_tunnel::SessionState::waiting);

    auto [second_local, second_target] = make_socket_pair(io_context);
    REQUIRE(session->try_attach_client_socket(std::move(second_local)));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{10});
    constexpr std::uint32_t second_stream = 2U;
    session->receive_wire_message(
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::TunnelProtocol::make_result(
            steam_tunnel::FrameType::tcp_open_response, second_stream,
            steam_tunnel::ResultMessage{.result_code = 0U, .message = {}})));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{10});

    REQUIRE(session->state() == steam_tunnel::SessionState::active);
    REQUIRE(sent_messages.size() >= 2U);
    static_cast<void>(first_target);
    static_cast<void>(second_target);

    session->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}

TEST_CASE("Steam send queue overflow closes only the active client stream") {
    asio::io_context io_context;
    steam_tunnel::TunnelSessionOptions options = client_options();
    options.queue_limit_bytes = steam_tunnel::TunnelProtocol::max_tcp_data_payload_size;
    std::vector<std::vector<std::byte>> sent_messages;
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, options,
        [&](const std::span<const std::byte> message, steam_tunnel::DeliveryMode) {
            sent_messages.emplace_back(message.begin(), message.end());
            return steam_tunnel::SendOutcome::queued;
        },
        [&](steam_tunnel::DeliveryMode) {
            return steam_tunnel::SendQueueStatus{.pending_bytes = options.queue_limit_bytes};
        },
        [](int, std::string) {});
    session->start();
    accept_client_peer(session, io_context);

    auto [local_socket, target_socket] = make_socket_pair(io_context);
    REQUIRE(session->try_attach_client_socket(std::move(local_socket)));
    io_context.run_for(std::chrono::milliseconds{10});
    session->receive_wire_message(
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::TunnelProtocol::make_result(
            steam_tunnel::FrameType::tcp_open_response, 1U,
            steam_tunnel::ResultMessage{.result_code = 0U, .message = {}})));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});

    REQUIRE(session->state() == steam_tunnel::SessionState::waiting);
    REQUIRE(sent_messages.size() >= 2U);
    const steam_tunnel::Frame close =
        steam_tunnel::TunnelProtocol::deserialize(sent_messages.back());
    REQUIRE(close.type == steam_tunnel::FrameType::tcp_close);
    REQUIRE(steam_tunnel::TunnelProtocol::parse_tcp_close(close).code == 2U);
    static_cast<void>(target_socket);

    session->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}

TEST_CASE("Steam transport disconnect stops the session without a close callback loop") {
    asio::io_context io_context;
    bool transport_close_requested = false;
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, client_options(),
        [](std::span<const std::byte>, steam_tunnel::DeliveryMode) {
            return steam_tunnel::SendOutcome::queued;
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [&](int, std::string) { transport_close_requested = true; });
    session->start();

    session->transport_disconnected("test transport disconnected");
    io_context.run_for(std::chrono::milliseconds{20});

    REQUIRE(session->state() == steam_tunnel::SessionState::stopped);
    REQUIRE_FALSE(transport_close_requested);
}

TEST_CASE("Minimum queue budget forwards full TCP reads without header overflow") {
    asio::io_context io;
    auto options = client_options();
    options.queue_limit_bytes = 32768U;
    std::size_t delivered{};
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io, options,
        [&](std::span<const std::byte> wire, steam_tunnel::DeliveryMode) {
            const auto frame = steam_tunnel::TunnelProtocol::deserialize(wire);
            if (frame.type == steam_tunnel::FrameType::tcp_data) {
                REQUIRE(wire.size() <= options.queue_limit_bytes);
                delivered += frame.payload.size();
            }
            return steam_tunnel::SendOutcome::queued;
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [](int, std::string) {});
    session->start();
    accept_client_peer(session, io);
    auto [local, peer] = make_socket_pair(io);
    REQUIRE(session->try_attach_client_socket(std::move(local)));
    io.restart();
    io.run_for(std::chrono::milliseconds{10});
    session->receive_wire_message(
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::TunnelProtocol::make_result(
            steam_tunnel::FrameType::tcp_open_response, 1U, steam_tunnel::ResultMessage{})));
    std::vector<std::byte> data(49152U, std::byte{42});
    asio::write(peer, asio::buffer(data));
    io.restart();
    io.run_for(std::chrono::milliseconds{100});
    REQUIRE(delivered == data.size());
    REQUIRE(session->state() == steam_tunnel::SessionState::active);
    session->stop();
    io.restart();
    io.run_for(std::chrono::milliseconds{10});
}

TEST_CASE("TCP reads follow Steam queue delay and resume without losing ordered bytes") {
    using namespace std::chrono_literals;
    asio::io_context io;
    steam_tunnel::SendQueueStatus queue{
        .unacked_bytes = 40U * 1024U,
        .rate_bytes_per_second = 256 * 1024,
        .estimated_wait = 50ms,
    };
    std::vector<std::byte> delivered;
    std::size_t peak_pending{};
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io, client_options(),
        [&](std::span<const std::byte> wire, steam_tunnel::DeliveryMode) {
            const auto frame = steam_tunnel::TunnelProtocol::deserialize(wire);
            if (frame.type == steam_tunnel::FrameType::tcp_data) {
                queue.pending_bytes += wire.size();
                peak_pending = std::max(peak_pending, queue.pending_bytes);
                delivered.insert(delivered.end(), frame.payload.begin(), frame.payload.end());
            }
            return steam_tunnel::SendOutcome::queued;
        },
        [&](steam_tunnel::DeliveryMode) { return queue; },
        [](int, std::string) {});
    session->start();
    accept_client_peer(session, io);
    session->set_latency_diagnostics(true);
    auto [local, peer] = make_socket_pair(io);
    REQUIRE(session->try_attach_client_socket(std::move(local)));
    const auto pump = [&] {
        io.restart();
        io.run_for(35ms);
    };
    pump();
    session->receive_wire_message(
        steam_tunnel::TunnelProtocol::serialize(steam_tunnel::TunnelProtocol::make_result(
            steam_tunnel::FrameType::tcp_open_response, 1U, steam_tunnel::ResultMessage{})));
    std::vector<std::byte> data(96U * 1024U);
    for (std::size_t index = 0; index < data.size(); ++index)
        data[index] = static_cast<std::byte>(index % 251U);
    asio::write(peer, asio::buffer(data));

    pump();
    REQUIRE(session->tcp_state() == steam_tunnel::ChannelState::active);
    REQUIRE(delivered.empty());

    queue.estimated_wait = 26ms;
    pump();
    REQUIRE(delivered.empty());

    // When the SDK estimate is unavailable, the byte-to-rate ratio still protects the queue.
    queue.estimated_wait.reset();
    queue.pending_bytes = 7U * 1024U;
    pump();
    REQUIRE(delivered.empty());
    const auto paused = session->take_tcp_latency_samples();
    CHECK(paused.read_pause_starts == 1);
    CHECK(paused.read_delay_checks > 1);
    CHECK(paused.read_retry_late.count > 0);
    CHECK(paused.read_pause_age.peak >= 30ms);

    constexpr std::size_t wire_budget = (256U * 1024U * 50U) / 1000U;
    for (int refill = 0; refill < 20 && delivered.size() < data.size(); ++refill) {
        queue.pending_bytes = 0;
        const auto before = delivered.size();
        pump();
        REQUIRE(delivered.size() > before);
        REQUIRE(peak_pending <= wire_budget + 1200U);
        REQUIRE(session->tcp_state() == steam_tunnel::ChannelState::active);
    }
    REQUIRE(delivered == data);
    REQUIRE(peak_pending >= wire_budget);

    session->stop();
    pump();
}

TEST_CASE("Client and Host sessions bridge a local TCP echo through a test transport") {
    asio::io_context io_context;
    asio::ip::tcp::acceptor target_server{
        io_context, asio::ip::tcp::endpoint{asio::ip::address_v4::loopback(), 0}};
    std::optional<asio::ip::tcp::socket> backend_socket;
    std::array<std::byte, 64> echo_buffer{};
    target_server.async_accept([&](const std::error_code& error, asio::ip::tcp::socket socket) {
        if (error) {
            return;
        }
        backend_socket.emplace(std::move(socket));
        backend_socket->async_read_some(
            asio::buffer(echo_buffer),
            [&](const std::error_code& read_error, const std::size_t size) {
                if (!read_error) {
                    asio::async_write(*backend_socket, asio::buffer(echo_buffer.data(), size),
                                      [](const std::error_code&, std::size_t) {});
                }
            });
    });

    steam_tunnel::TunnelSessionOptions host_options = client_options();
    host_options.role = steam_tunnel::SessionRole::host;
    host_options.target_port = target_server.local_endpoint().port();
    std::shared_ptr<steam_tunnel::TunnelSession> host;
    std::shared_ptr<steam_tunnel::TunnelSession> client;
    host = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, host_options,
        [&](const std::span<const std::byte> message, steam_tunnel::DeliveryMode) {
            client->receive_wire_message(message);
            return steam_tunnel::SendOutcome::queued;
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [](int, std::string) {});
    client = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, client_options(),
        [&](const std::span<const std::byte> message, steam_tunnel::DeliveryMode) {
            host->receive_wire_message(message);
            return steam_tunnel::SendOutcome::queued;
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [](int, std::string) {});
    host->start();
    client->start();
    io_context.run_for(std::chrono::milliseconds{20});

    auto [local_socket, local_client] = make_socket_pair(io_context);
    REQUIRE(client->try_attach_client_socket(std::move(local_socket)));
    io_context.run_for(std::chrono::milliseconds{100});
    REQUIRE(host->state() == steam_tunnel::SessionState::active);
    REQUIRE(client->state() == steam_tunnel::SessionState::active);

    const std::array<std::byte, 5> payload{std::byte{0x11}, std::byte{0x22}, std::byte{0x33},
                                           std::byte{0x44}, std::byte{0x55}};
    asio::write(local_client, asio::buffer(payload));
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{100});

    REQUIRE(local_client.available() == payload.size());
    std::array<std::byte, payload.size()> received{};
    asio::read(local_client, asio::buffer(received));
    REQUIRE(received == payload);

    client->stop();
    host->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}

TEST_CASE("Client and Host sessions bridge a UDP echo through unreliable tunnel frames") {
    using namespace std::chrono_literals;
    asio::io_context io_context;
    asio::ip::udp::socket target{io_context,
                                 asio::ip::udp::endpoint{asio::ip::address_v4::loopback(), 0}};
    std::array<std::byte, 64> echo_buffer{};
    asio::ip::udp::endpoint source;
    target.async_receive_from(asio::buffer(echo_buffer), source,
                              [&](const std::error_code& error, const std::size_t size) {
                                  if (!error) {
                                      target.async_send_to(
                                          asio::buffer(echo_buffer.data(), size), source,
                                          [](const std::error_code&, std::size_t) {});
                                  }
                              });

    steam_tunnel::TunnelSessionOptions host_options = client_options();
    host_options.role = steam_tunnel::SessionRole::host;
    host_options.connection_type = steam_tunnel::ConnectionType::udp;
    host_options.target_port = target.local_endpoint().port();
    steam_tunnel::TunnelSessionOptions client_udp_options = client_options();
    client_udp_options.connection_type = steam_tunnel::ConnectionType::udp;
    std::shared_ptr<steam_tunnel::TunnelSession> host;
    std::shared_ptr<steam_tunnel::TunnelSession> client;
    std::vector<std::byte> response;
    std::vector<steam_tunnel::SessionEventKind> host_events;
    std::vector<steam_tunnel::SessionEventKind> client_events;
    const auto deliver = [](steam_tunnel::TunnelSession& session,
                            std::span<const std::byte> message, steam_tunnel::DeliveryMode mode) {
        std::optional<steam_tunnel::TransportReceiveTiming> timing;
        if (mode == steam_tunnel::DeliveryMode::unreliable_no_delay) {
            timing = steam_tunnel::TransportReceiveTiming{
                .polled_at = std::chrono::steady_clock::now(),
                .steam_receive_wait = 25ms,
                .poll = steam_tunnel::ReceivePollContext{.gap = 30ms, .messages = 2},
            };
        }
        session.receive_wire_message(message, timing);
        return steam_tunnel::SendOutcome::queued;
    };
    host = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, host_options,
        [&](const std::span<const std::byte> message, steam_tunnel::DeliveryMode mode) {
            return deliver(*client, message, mode);
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [](int, std::string) {},
        [&](steam_tunnel::SessionState, const steam_tunnel::SessionEventKind event_kind,
            std::string_view) { host_events.push_back(event_kind); });
    client = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, client_udp_options,
        [&](const std::span<const std::byte> message, steam_tunnel::DeliveryMode mode) {
            return deliver(*host, message, mode);
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [](int, std::string) {},
        [&](steam_tunnel::SessionState, const steam_tunnel::SessionEventKind event_kind,
            std::string_view) { client_events.push_back(event_kind); },
        steam_tunnel::TunnelSession::ReadyHandler{},
        [&](const std::span<const std::byte> datagram,
            steam_tunnel::UdpForwarder::WriteTimingHandler timing) {
            response.assign(datagram.begin(), datagram.end());
            if (timing) {
                const auto now = std::chrono::steady_clock::now();
                timing(now, now, 1);
            }
            return std::nullopt;
        });
    host->set_latency_diagnostics(true);
    client->set_latency_diagnostics(true);
    host->start();
    client->start();
    io_context.run_for(std::chrono::milliseconds{80});

    const std::vector<std::byte> payload{std::byte{0x10}, std::byte{0x20}, std::byte{0x30},
                                         std::byte{0x40}};
    client->receive_local_udp_datagram(payload);
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{160});
    REQUIRE(response == payload);
    REQUIRE(client->statistics().udp_to_steam_datagrams == 1U);
    REQUIRE(client->statistics().steam_to_udp_datagrams == 1U);
    REQUIRE(host->statistics().steam_to_udp_datagrams == 1U);
    REQUIRE(host->statistics().udp_to_steam_datagrams == 1U);
    for (const auto& session : {host, client}) {
        const auto stats = session->take_udp_latency_samples();
        CHECK(stats.tx_datagrams == 1);
        CHECK(stats.rx_datagrams == 1);
        CHECK(stats.rx_bytes == payload.size());
        CHECK(stats.socket_write.count == 1);
        CHECK(stats.write_queue_depth_peak == 1);
        CHECK(stats.steam_to_socket.peak >= 25ms);
        CHECK(stats.steam_receive_over_20ms == 1);
        REQUIRE(stats.receive_peak_poll);
        CHECK(stats.receive_peak_poll->gap == 30ms);
        CHECK(session->take_tcp_latency_samples().steam_receive_wait.count == 0);
        CHECK(session->take_udp_latency_samples().rx_datagrams == 0);
        session->set_latency_diagnostics(false);
    }
    client->receive_local_udp_datagram(payload);
    io_context.restart();
    io_context.run_for(70ms);
    CHECK(client->take_udp_latency_samples().tx_datagrams == 0);
    CHECK(host->take_udp_latency_samples().rx_datagrams == 0);
    REQUIRE(std::ranges::count(host_events, steam_tunnel::SessionEventKind::udp_to_local) == 2);
    REQUIRE(std::ranges::count(host_events, steam_tunnel::SessionEventKind::udp_to_steam) == 1);
    REQUIRE(std::ranges::count(client_events, steam_tunnel::SessionEventKind::udp_to_local) == 1);
    REQUIRE(std::ranges::count(client_events, steam_tunnel::SessionEventKind::udp_to_steam) == 2);

    client->stop();
    host->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}

TEST_CASE("Host session reports a connected UDP socket runtime error as a structured event") {
    asio::io_context io_context;
    asio::ip::udp::socket reservation{io_context,
                                      asio::ip::udp::endpoint{asio::ip::address_v4::loopback(), 0}};
    const std::uint16_t unavailable_port = reservation.local_endpoint().port();
    reservation.close();

    steam_tunnel::TunnelSessionOptions options = client_options();
    options.role = steam_tunnel::SessionRole::host;
    options.connection_type = steam_tunnel::ConnectionType::udp;
    options.target_port = unavailable_port;
    std::vector<steam_tunnel::SessionEventKind> events;
    const auto session = std::make_shared<steam_tunnel::TunnelSession>(
        io_context, options,
        [](std::span<const std::byte>, steam_tunnel::DeliveryMode) {
            return steam_tunnel::SendOutcome::queued;
        },
        [](steam_tunnel::DeliveryMode) { return steam_tunnel::SendQueueStatus{}; },
        [](int, std::string) {},
        [&](steam_tunnel::SessionState, const steam_tunnel::SessionEventKind event_kind,
            std::string_view) { events.push_back(event_kind); });
    session->start();

    const steam_tunnel::SessionOpenRequest request{
        .application_version = options.application_version,
        .connection_type = options.connection_type,
        .session_nonce = options.session_nonce,
    };
    session->receive_wire_message(steam_tunnel::TunnelProtocol::serialize(
        steam_tunnel::TunnelProtocol::make_session_open(request)));
    io_context.run_for(std::chrono::milliseconds{100});

    const std::array<std::byte, 1> payload{std::byte{0x42}};
    session->receive_wire_message(steam_tunnel::TunnelProtocol::serialize(steam_tunnel::Frame{
        .type = steam_tunnel::FrameType::udp_datagram,
        .channel_id = steam_tunnel::TunnelProtocol::udp_channel_id,
        .payload = std::vector<std::byte>{payload.begin(), payload.end()},
    }));
    io_context.restart();
    io_context.run_for(std::chrono::seconds{1});

    REQUIRE(std::ranges::count(events, steam_tunnel::SessionEventKind::udp_runtime_error) == 1);
    REQUIRE(session->udp_state() == steam_tunnel::ChannelState::error);

    session->stop();
    io_context.restart();
    io_context.run_for(std::chrono::milliseconds{20});
}
