#pragma once

#include <asio/io_context.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/steady_timer.hpp>
#include <asio/strand.hpp>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <system_error>

namespace steam_tunnel {

/** @brief Result of one asynchronous TCP connection attempt. */
struct TcpConnectResult {
    std::error_code error;
    std::optional<asio::ip::tcp::socket> socket;
};

/** @brief Resolves and connects to the Host-configured target TCP server with a timeout. */
class TcpConnector final : public std::enable_shared_from_this<TcpConnector> {
  public:
    using CompletionHandler = std::function<void(TcpConnectResult)>;

    /** @brief Constructs an inactive connector associated with an I/O context. */
    explicit TcpConnector(asio::io_context& io_context);

    /**
     * @brief Starts one DNS resolution and TCP connection attempt.
     * @param host Destination configured locally by Host.
     * @param port Destination TCP port.
     * @param timeout Maximum duration for resolution and connection.
     * @param handler Completion handler invoked exactly once.
     * @note The object must be owned by std::shared_ptr before this method is called.
     */
    void connect(std::string host, std::uint16_t port, std::chrono::steady_clock::duration timeout,
                 CompletionHandler handler);

    /** @brief Cancels an active attempt and completes it with operation_aborted. */
    void cancel() noexcept;

  private:
    void complete(const std::error_code& error);

    asio::strand<asio::io_context::executor_type> strand_;
    asio::ip::tcp::resolver resolver_;
    asio::ip::tcp::socket socket_;
    asio::steady_timer timeout_timer_;
    CompletionHandler completion_handler_;
    bool started_{};
    bool completed_{};
};

} // namespace steam_tunnel
