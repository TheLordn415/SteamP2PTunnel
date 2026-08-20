#pragma once

#include <asio/io_context.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/strand.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

namespace steam_tunnel {

/** @brief Reports local TCP listener configuration or bind failures. */
class TcpServerError final : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

/** @brief Asynchronous loopback TCP listener used by Client mode. */
class TcpServer final : public std::enable_shared_from_this<TcpServer> {
  public:
    using AcceptHandler = std::function<void(asio::ip::tcp::socket)>;

    /** @brief Constructs an inactive listener associated with an I/O context. */
    explicit TcpServer(asio::io_context& io_context);

    /**
     * @brief Binds the first available loopback port and begins accepting connections.
     * @param bind_host Must be 127.0.0.1 for version 0.4.2.
     * @param range_start First candidate port.
     * @param range_end Last candidate port, inclusive.
     * @param port_override Optional diagnostic port that bypasses range scanning.
     * @param handler Handler invoked for every accepted socket.
     * @return Selected local TCP port.
     * @throws TcpServerError if no requested port can be bound.
     * @note The object must be owned by std::shared_ptr before this method is called.
     */
    [[nodiscard]] std::uint16_t start(const std::string& bind_host, std::uint16_t range_start,
                                      std::uint16_t range_end,
                                      std::optional<std::uint16_t> port_override,
                                      AcceptHandler handler);

    /** @brief Cancels pending accepts and closes the listener. */
    void stop() noexcept;

    /** @brief Returns the selected port, or zero before a successful start. */
    [[nodiscard]] std::uint16_t port() const noexcept;

    /** @brief Returns true while the accept loop is active. */
    [[nodiscard]] bool running() const noexcept;

  private:
    void accept_next();

    asio::strand<asio::io_context::executor_type> strand_;
    asio::ip::tcp::acceptor acceptor_;
    AcceptHandler accept_handler_;
    std::atomic_uint16_t selected_port_{};
    std::atomic_bool running_{};
};

} // namespace steam_tunnel
