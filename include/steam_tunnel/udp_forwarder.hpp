#pragma once

#include "steam_tunnel/delivery.hpp"
#include "steam_tunnel/tunnel_protocol.hpp"

#include <asio/io_context.hpp>
#include <asio/ip/udp.hpp>
#include <asio/strand.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace steam_tunnel {

/** @brief Reports local UDP bind and destination preparation failures. */
class UdpForwarderError final : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

/** @brief Lock-free snapshot of one UDP socket's forwarding counters. */
struct UdpForwarderStatistics {
    std::uint64_t received_datagrams{};
    std::uint64_t received_bytes{};
    std::uint64_t sent_datagrams{};
    std::uint64_t sent_bytes{};
    std::uint64_t dropped_datagrams{};
};

/** @brief Owns either a loopback Client UDP endpoint or a connected Host target socket. */
class UdpForwarder final : public std::enable_shared_from_this<UdpForwarder> {
  public:
    using DatagramHandler = std::function<void(std::span<const std::byte>)>;
    using ReadyHandler = std::function<void(std::error_code)>;
    using ErrorHandler = std::function<void(const std::string&)>;
    using DropHandler = std::function<void(UdpDropReason)>;
    using WriteTimingHandler = std::function<void(std::chrono::steady_clock::time_point started,
                                                  std::chrono::steady_clock::time_point finished,
                                                  std::size_t outstanding)>;

    explicit UdpForwarder(asio::io_context& io_context);
    ~UdpForwarder();

    UdpForwarder(const UdpForwarder&) = delete;
    UdpForwarder& operator=(const UdpForwarder&) = delete;
    UdpForwarder(UdpForwarder&&) = delete;
    UdpForwarder& operator=(UdpForwarder&&) = delete;

    /** @brief Binds one exact loopback port and starts receiving local Client datagrams. */
    [[nodiscard]] std::uint16_t start_client(const std::string& bind_host, std::uint16_t port,
                                             std::chrono::seconds endpoint_idle_timeout,
                                             DatagramHandler handler,
                                             ErrorHandler error_handler = {},
                                             DropHandler drop_handler = {});

    /** @brief Resolves and connects a Host socket before invoking the completion handler. */
    void start_host(std::string target_host, std::uint16_t target_port,
                    DatagramHandler handler, ReadyHandler ready_handler,
                    ErrorHandler error_handler = {}, DropHandler drop_handler = {});

    /** @brief Schedules one UDP write. Returns a drop reason if the write cannot be queued. */
    [[nodiscard]] std::optional<UdpDropReason> try_send(std::span<const std::byte> datagram,
                                                        WriteTimingHandler timing = {});

    /** @brief Cancels resolver/socket operations and releases the bound port. */
    void stop() noexcept;

    [[nodiscard]] bool running() const noexcept;
    [[nodiscard]] std::uint16_t port() const noexcept;
    [[nodiscard]] UdpForwarderStatistics statistics() const noexcept;

  private:
    enum class Role : std::uint8_t { none, client, host };

    struct PendingWrite {
        std::vector<std::byte> datagram;
        WriteTimingHandler timing;
        std::size_t outstanding{};
        std::uint64_t endpoint_generation{};
    };

    void begin_receive();
    void begin_host_resolve(bool initial_attempt);
    void begin_send();
    void discard_pending_writes(std::optional<UdpDropReason> reason);
    void handle_socket_failure(const std::string& context, const std::error_code& error);
    void record_async_drop(UdpDropReason reason);

    asio::strand<asio::io_context::executor_type> strand_;
    asio::ip::udp::resolver resolver_;
    asio::ip::udp::socket socket_;
    Role role_{Role::none};
    DatagramHandler datagram_handler_;
    ReadyHandler ready_handler_;
    ErrorHandler error_handler_;
    DropHandler drop_handler_;
    std::string target_host_;
    std::uint16_t target_port_{};
    std::chrono::seconds endpoint_idle_timeout_{};
    asio::ip::udp::endpoint receive_endpoint_;
    asio::ip::udp::endpoint client_endpoint_;
    std::chrono::steady_clock::time_point client_last_activity_{};
    std::atomic_uint64_t client_endpoint_generation_{};
    bool resolving_{};
    std::atomic_bool stopped_{};
    std::deque<std::shared_ptr<PendingWrite>> pending_writes_;
    bool write_in_progress_{};
    std::array<std::byte, TunnelProtocol::max_udp_datagram_payload_size> receive_buffer_{};
    std::atomic_bool running_{};
    std::atomic_size_t write_slots_used_{};
    std::atomic_uint16_t selected_port_{};
    std::atomic_uint64_t received_datagrams_{};
    std::atomic_uint64_t received_bytes_{};
    std::atomic_uint64_t sent_datagrams_{};
    std::atomic_uint64_t sent_bytes_{};
    std::atomic_uint64_t dropped_datagrams_{};
};

} // namespace steam_tunnel
