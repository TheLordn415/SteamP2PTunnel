#pragma once

#include "steam_tunnel/config.hpp"
#include "steam_tunnel/delivery.hpp"
#include "steam_tunnel/tcp_server.hpp"
#include "steam_tunnel/udp_forwarder.hpp"

#include <asio/io_context.hpp>
#include <asio/ip/tcp.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>

namespace steam_tunnel {

/** @brief Reports failure to bind the requested local protocol set atomically. */
class ClientListenersError final : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

struct ClientListenerOptions {
    ConnectionType connection_type{ConnectionType::tcp};
    std::string bind_host{"127.0.0.1"};
    std::uint16_t range_start{27020};
    std::uint16_t range_end{27030};
    std::optional<std::uint16_t> port_override;
    std::chrono::seconds udp_endpoint_idle_timeout{60};
};

/** @brief Coordinates atomic startup of loopback TCP and UDP Client listeners. */
class ClientListeners final {
  public:
    using TcpHandler = TcpServer::AcceptHandler;
    using UdpHandler = UdpForwarder::DatagramHandler;
    using ErrorHandler = UdpForwarder::ErrorHandler;
    using DropHandler = UdpForwarder::DropHandler;

    explicit ClientListeners(asio::io_context& io_context);

    /** @brief Binds all enabled protocols to one selected numeric port. */
    [[nodiscard]] std::uint16_t start(const ClientListenerOptions& options,
                                      TcpHandler tcp_handler, UdpHandler udp_handler,
                                      ErrorHandler udp_error_handler = {},
                                      DropHandler udp_drop_handler = {});

    void stop() noexcept;
    [[nodiscard]] std::optional<UdpDropReason>
    try_send_udp(std::span<const std::byte> datagram, UdpForwarder::WriteTimingHandler timing = {});
    [[nodiscard]] std::uint16_t port() const noexcept;
    [[nodiscard]] bool tcp_running() const noexcept;
    [[nodiscard]] bool udp_running() const noexcept;

  private:
    asio::io_context& io_context_;
    std::shared_ptr<TcpServer> tcp_server_;
    std::atomic<std::shared_ptr<UdpForwarder>> udp_forwarder_;
    std::atomic_uint16_t selected_port_{};
};

} // namespace steam_tunnel
