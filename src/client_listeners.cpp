#include "steam_tunnel/client_listeners.hpp"

#include <cstdint>
#include <exception>
#include <utility>

namespace steam_tunnel {

ClientListeners::ClientListeners(asio::io_context& io_context) : io_context_{io_context} {}

std::uint16_t ClientListeners::start(const ClientListenerOptions& options,
                                     TcpHandler tcp_handler, UdpHandler udp_handler,
                                     ErrorHandler udp_error_handler,
                                     DropHandler udp_drop_handler) {
    if (tcp_server_ || udp_forwarder_.load() || selected_port_ != 0U) {
        throw ClientListenersError("Client listeners are already active");
    }
    if ((supports_tcp(options.connection_type) && !tcp_handler) ||
        (supports_udp(options.connection_type) && !udp_handler) || options.range_start == 0U ||
        options.range_start > options.range_end) {
        throw ClientListenersError("Client listener options are invalid");
    }

    const std::uint32_t first = options.port_override.value_or(options.range_start);
    const std::uint32_t last = options.port_override.value_or(options.range_end);
    std::string last_error = "No local port candidates were checked";
    for (std::uint32_t candidate = first; candidate <= last; ++candidate) {
        std::shared_ptr<TcpServer> tcp;
        std::shared_ptr<UdpForwarder> udp;
        try {
            if (supports_tcp(options.connection_type)) {
                tcp = std::make_shared<TcpServer>(io_context_);
                static_cast<void>(tcp->start(options.bind_host,
                                             static_cast<std::uint16_t>(candidate),
                                             static_cast<std::uint16_t>(candidate),
                                             static_cast<std::uint16_t>(candidate), tcp_handler));
            }
            if (supports_udp(options.connection_type)) {
                udp = std::make_shared<UdpForwarder>(io_context_);
                static_cast<void>(udp->start_client(
                    options.bind_host, static_cast<std::uint16_t>(candidate),
                    options.udp_endpoint_idle_timeout, udp_handler, udp_error_handler,
                    udp_drop_handler));
            }
        } catch (const std::exception& error) {
            last_error = error.what();
            if (tcp) {
                tcp->stop();
            }
            if (udp) {
                udp->stop();
            }
            continue;
        }

        tcp_server_ = std::move(tcp);
        udp_forwarder_.store(std::move(udp));
        selected_port_ = static_cast<std::uint16_t>(candidate);
        return selected_port_;
    }

    const std::string scope = options.port_override ? "requested local port" : "configured range";
    throw ClientListenersError("Cannot bind all enabled protocols on the " + scope + ": " +
                               last_error);
}

void ClientListeners::stop() noexcept {
    selected_port_ = 0U;
    if (tcp_server_) {
        tcp_server_->stop();
        tcp_server_.reset();
    }
    if (const auto udp = udp_forwarder_.exchange({}))
        udp->stop();
}

std::optional<UdpDropReason>
ClientListeners::try_send_udp(const std::span<const std::byte> datagram,
                              UdpForwarder::WriteTimingHandler timing) {
    const auto udp = udp_forwarder_.load();
    return udp ? udp->try_send(datagram, std::move(timing))
               : std::optional{UdpDropReason::local_unavailable};
}

std::uint16_t ClientListeners::port() const noexcept { return selected_port_; }

bool ClientListeners::tcp_running() const noexcept {
    return tcp_server_ && tcp_server_->running();
}

bool ClientListeners::udp_running() const noexcept {
    const auto udp = udp_forwarder_.load();
    return udp && udp->running();
}

} // namespace steam_tunnel
