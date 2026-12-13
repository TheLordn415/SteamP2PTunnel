#pragma once

#include "steam_tunnel/lobby_invitations.hpp"
#include "steam_tunnel/log_file.hpp"
#include "steam_tunnel/status_snapshot.hpp"

#include <asio/io_context.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/strand.hpp>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>

namespace steam_tunnel {

/** @brief Reports local status HTTP listener configuration or bind failures. */
class StatusHttpServerError final : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

/** @brief Serves local status web assets and immutable JSON snapshots on loopback. */
class StatusHttpServer final : public std::enable_shared_from_this<StatusHttpServer> {
  public:
    using SnapshotProvider = std::function<std::shared_ptr<const StatusSnapshot>()>;
    using KickHandler = std::function<bool(std::uint64_t)>;
    using ControlHandler = std::function<bool(ControlCommand)>;
    using LogProvider = std::function<LogChunk(std::string_view)>;
    using FriendProvider = std::function<std::shared_ptr<const FriendListSnapshot>()>;

    /**
     * @brief Constructs an inactive loopback server.
     * @param io_context I/O context that owns all listener and connection operations.
     * @param web_root Directory containing index.html, styles.css, and app.js.
     * @param snapshot_provider Thread-safe provider that returns the latest immutable snapshot.
     * @param kick_handler Thread-safe handler that queues a validated Host kick request.
     */
    StatusHttpServer(asio::io_context& io_context, std::filesystem::path web_root,
                     SnapshotProvider snapshot_provider, KickHandler kick_handler = {},
                     ControlHandler control_handler = {}, LogProvider log_provider = {},
                     FriendProvider friend_provider = {});

    /**
     * @brief Binds 127.0.0.1 and begins accepting HTTP connections.
     * @param port Requested port, or zero to select an ephemeral port.
     * @return Selected local port.
     * @throws StatusHttpServerError if the listener cannot be started.
     * @note The object must be owned by std::shared_ptr before this method is called.
     */
    [[nodiscard]] std::uint16_t start(std::uint16_t port);

    /** @brief Cancels pending accepts and closes the listener. */
    void stop() noexcept;

    /** @brief Returns the selected port, or zero while inactive. */
    [[nodiscard]] std::uint16_t port() const noexcept;

    /** @brief Returns true while the accept loop is active. */
    [[nodiscard]] bool running() const noexcept;

  private:
    void accept_next();

    asio::strand<asio::io_context::executor_type> strand_;
    asio::ip::tcp::acceptor acceptor_;
    std::filesystem::path web_root_;
    SnapshotProvider snapshot_provider_;
    KickHandler kick_handler_;
    ControlHandler control_handler_;
    LogProvider log_provider_;
    FriendProvider friend_provider_;
    std::string control_token_;
    std::shared_ptr<const std::string> index_html_;
    std::shared_ptr<const std::string> styles_css_;
    std::shared_ptr<const std::string> app_js_;
    std::atomic_uint16_t selected_port_{};
    std::atomic_bool running_{};
};

} // namespace steam_tunnel
