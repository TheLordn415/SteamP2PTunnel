#include "steam_tunnel/tcp_connector.hpp"

#include <asio/bind_executor.hpp>
#include <asio/connect.hpp>
#include <asio/error.hpp>
#include <asio/post.hpp>
#include <spdlog/spdlog.h>

#include <utility>

namespace steam_tunnel {

TcpConnector::TcpConnector(asio::io_context& io_context)
    : strand_{asio::make_strand(io_context)}, resolver_{strand_}, socket_{strand_},
      timeout_timer_{strand_} {}

void TcpConnector::connect(std::string host, const std::uint16_t port,
                           const std::chrono::steady_clock::duration timeout,
                           CompletionHandler handler) {
    if (started_) {
        throw std::logic_error("TcpConnector supports one connection attempt");
    }
    if (host.empty() || port == 0U || timeout <= std::chrono::steady_clock::duration::zero()) {
        throw std::invalid_argument("TCP connection parameters are invalid");
    }

    started_ = true;
    completion_handler_ = std::move(handler);
    const std::shared_ptr<TcpConnector> self = shared_from_this();

    timeout_timer_.expires_after(timeout);
    timeout_timer_.async_wait(asio::bind_executor(strand_, [self](const std::error_code& error) {
        if (!error && !self->completed_) {
            std::error_code ignored;
            self->resolver_.cancel();
            self->socket_.cancel(ignored);
            self->socket_.close(ignored);
            self->complete(asio::error::timed_out);
        }
    }));

    resolver_.async_resolve(
        std::move(host), std::to_string(port),
        asio::bind_executor(
            strand_, [self](const std::error_code& error,
                            const asio::ip::tcp::resolver::results_type& endpoints) {
                if (error) {
                    self->complete(error);
                    return;
                }
                asio::async_connect(
                    self->socket_, endpoints,
                    asio::bind_executor(self->strand_, [self](const std::error_code& connect_error,
                                                              const asio::ip::tcp::endpoint&) {
                        self->complete(connect_error);
                    }));
            }));
}

void TcpConnector::cancel() noexcept {
    const std::weak_ptr<TcpConnector> weak = weak_from_this();
    asio::post(strand_, [weak] {
        if (const std::shared_ptr<TcpConnector> self = weak.lock(); self && !self->completed_) {
            self->resolver_.cancel();
            std::error_code ignored;
            self->socket_.cancel(ignored);
            self->socket_.close(ignored);
            self->complete(asio::error::operation_aborted);
        }
    });
}

void TcpConnector::complete(const std::error_code& error) {
    if (completed_) {
        return;
    }
    completed_ = true;
    std::error_code ignored;
    timeout_timer_.cancel(ignored);

    TcpConnectResult result{.error = error};
    if (!error) {
        std::error_code option_error;
        socket_.set_option(asio::ip::tcp::no_delay(true), option_error);
        if (option_error) {
            spdlog::warn("Cannot enable TCP_NODELAY for the target game socket: {}",
                         option_error.message());
        }
        result.socket.emplace(std::move(socket_));
    }
    if (completion_handler_) {
        CompletionHandler handler = std::move(completion_handler_);
        handler(std::move(result));
    }
}

} // namespace steam_tunnel
