#include "steam_tunnel/tcp_server.hpp"

#include <asio/bind_executor.hpp>
#include <asio/dispatch.hpp>
#include <asio/error.hpp>
#include <asio/ip/address.hpp>
#include <spdlog/spdlog.h>

#include <utility>

namespace steam_tunnel {

TcpServer::TcpServer(asio::io_context& io_context)
    : strand_{asio::make_strand(io_context)}, acceptor_{strand_} {}

std::uint16_t TcpServer::start(const std::string& bind_host, const std::uint16_t range_start,
                               const std::uint16_t range_end,
                               const std::optional<std::uint16_t> port_override,
                               AcceptHandler handler) {
    if (running_) {
        throw TcpServerError("TCP listener is already running");
    }
    std::error_code address_error;
    const asio::ip::address address = asio::ip::make_address(bind_host, address_error);
    if (address_error || !address.is_v4() || address.to_v4() != asio::ip::address_v4::loopback()) {
        throw TcpServerError("Client TCP listener must bind to 127.0.0.1");
    }
    if (range_start == 0U || range_start > range_end) {
        throw TcpServerError("Client TCP port range is invalid");
    }

    const std::uint32_t first = port_override.value_or(range_start);
    const std::uint32_t last = port_override.value_or(range_end);
    std::error_code last_error = asio::error::address_in_use;
    for (std::uint32_t candidate = first; candidate <= last; ++candidate) {
        std::error_code error;
        acceptor_.open(asio::ip::tcp::v4(), error);
        if (error) {
            throw TcpServerError("Cannot open the local TCP listener: " + error.message());
        }
        acceptor_.set_option(asio::socket_base::reuse_address(false), error);
        if (!error) {
            acceptor_.bind(asio::ip::tcp::endpoint{address, static_cast<std::uint16_t>(candidate)},
                           error);
        }
        if (!error) {
            acceptor_.listen(asio::socket_base::max_listen_connections, error);
        }
        if (!error) {
            selected_port_ = static_cast<std::uint16_t>(candidate);
            accept_handler_ = std::move(handler);
            running_ = true;
            accept_next();
            return selected_port_;
        }

        last_error = error;
        std::error_code ignored;
        acceptor_.close(ignored);
    }

    const std::string scope = port_override ? "requested diagnostic port" : "configured port range";
    throw TcpServerError("Cannot bind the " + scope + ": " + last_error.message());
}

void TcpServer::stop() noexcept {
    running_ = false;
    const std::weak_ptr<TcpServer> weak = weak_from_this();
    asio::dispatch(strand_, [weak] {
        if (const std::shared_ptr<TcpServer> self = weak.lock()) {
            std::error_code ignored;
            self->acceptor_.cancel(ignored);
            self->acceptor_.close(ignored);
            self->selected_port_ = 0U;
        }
    });
}

std::uint16_t TcpServer::port() const noexcept { return selected_port_; }

bool TcpServer::running() const noexcept { return running_; }

void TcpServer::accept_next() {
    if (!running_) {
        return;
    }
    const std::shared_ptr<TcpServer> self = shared_from_this();
    acceptor_.async_accept(asio::bind_executor(
        strand_, [self](const std::error_code& error, asio::ip::tcp::socket socket) mutable {
            if (!self->running_) {
                return;
            }
            if (!error && self->accept_handler_) {
                std::error_code option_error;
                socket.set_option(asio::ip::tcp::no_delay(true), option_error);
                if (option_error) {
                    spdlog::warn("Cannot enable TCP_NODELAY for the local game socket: {}",
                                 option_error.message());
                }
                self->accept_handler_(std::move(socket));
            }
            if (error != asio::error::operation_aborted) {
                self->accept_next();
            }
        }));
}

} // namespace steam_tunnel
