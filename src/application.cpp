#include "steam_tunnel/application.hpp"

#include "steam_tunnel/config.hpp"
#include "steam_tunnel/lobby_manager.hpp"
#include "steam_tunnel/logging.hpp"
#include "steam_tunnel/runtime_paths.hpp"
#include "steam_tunnel/session_nonce.hpp"
#include "steam_tunnel/steam_runtime.hpp"
#include "steam_tunnel/steam_transport.hpp"
#include "steam_tunnel/tcp_server.hpp"
#include "steam_tunnel/tunnel_session.hpp"
#include "steam_tunnel/version.hpp"

#include <asio/executor_work_guard.hpp>
#include <asio/io_context.hpp>

#include <Windows.h>
#include <conio.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace steam_tunnel {
namespace {

constexpr auto main_loop_interval = std::chrono::milliseconds{10};
constexpr std::array reconnect_delays{
    std::chrono::seconds{1},
    std::chrono::seconds{2},
    std::chrono::seconds{4},
};
constexpr auto pop_discovery_timeout = std::chrono::seconds{10};
constexpr auto pop_retry_delay = std::chrono::seconds{1};

std::string diagnostic_text(std::string value) {
    constexpr std::size_t max_length = 2048U;
    std::string result;
    result.reserve(std::min(value.size(), max_length));
    for (const char character : value) {
        if (result.size() >= max_length) {
            result.append("...");
            break;
        }
        if (character == '\r') {
            continue;
        }
        if (character == '\n') {
            result.append(" | ");
        } else if (character == '\t') {
            result.push_back(' ');
        } else {
            result.push_back(character);
        }
    }
    return result.empty() ? "not provided" : result;
}

std::string pop_label(const std::string& value) { return value.empty() ? "none" : value; }

class ConsoleSignalGuard final {
  public:
    explicit ConsoleSignalGuard(std::atomic_bool& stop_requested) {
        std::atomic_bool* expected = nullptr;
        if (!target_.compare_exchange_strong(expected, &stop_requested)) {
            throw std::runtime_error("A console signal handler is already installed");
        }
        if (SetConsoleCtrlHandler(&ConsoleSignalGuard::handle, TRUE) == FALSE) {
            target_ = nullptr;
            throw std::runtime_error("Cannot install the Windows console signal handler");
        }
        installed_ = true;
    }

    ~ConsoleSignalGuard() {
        if (installed_) {
            SetConsoleCtrlHandler(&ConsoleSignalGuard::handle, FALSE);
            target_ = nullptr;
        }
    }

    ConsoleSignalGuard(const ConsoleSignalGuard&) = delete;
    ConsoleSignalGuard& operator=(const ConsoleSignalGuard&) = delete;

  private:
    static BOOL WINAPI handle(const DWORD control_type) noexcept {
        if (control_type != CTRL_C_EVENT && control_type != CTRL_BREAK_EVENT &&
            control_type != CTRL_CLOSE_EVENT) {
            return FALSE;
        }
        if (std::atomic_bool* target = target_.load(); target != nullptr) {
            *target = true;
            return TRUE;
        }
        return FALSE;
    }

    static inline std::atomic<std::atomic_bool*> target_{nullptr};
    bool installed_{};
};

std::string state_name(const SessionState state) {
    switch (state) {
    case SessionState::waiting:
        return "waiting";
    case SessionState::handshaking:
        return "handshaking";
    case SessionState::active:
        return "active";
    case SessionState::stopped:
        return "stopped";
    }
    return "unknown";
}

} // namespace

class Application::Impl final {
  public:
    ~Impl() { shutdown(); }

    int run(const CliOptions& options) {
        if (run_called_) {
            throw std::logic_error("Application can only be run once");
        }
        run_called_ = true;
        options_ = options;

        if (options.command == Command::version) {
            std::cout << "Steam P2P Tunnel " << application_version << '\n';
            return 0;
        }

        const RuntimePaths paths = resolve_runtime_paths(options.config_path);
        create_default_config_if_missing(paths.config);
        config_ = load_config(paths.config);
        if (options.target_host) {
            config_.target_host = *options.target_host;
        }
        if (options.target_port) {
            config_.target_port = *options.target_port;
        }
        validate_config(config_);

        initialize_logging(config_.log_level);
        logging_initialized_ = true;
        spdlog::info("Starting Steam P2P Tunnel {}", application_version);

        try {
            steam_runtime_ =
                std::make_unique<SteamRuntime>(paths.steam_app_id, config_.steam_app_id);
            spdlog::info("Steam AppID: {} (Spacewar)", steam_runtime_->app_id());
            spdlog::info("Steam user: {}",
                         steam_runtime_->user_label(steam_runtime_->current_user_id()));
            spdlog::warn("This prototype runs in the Spacewar AppID 480 context");

            if (options.command == Command::check_steam) {
                std::cout << "Steam is available. AppID: " << steam_runtime_->app_id()
                          << ", Steam user: "
                          << steam_runtime_->user_label(steam_runtime_->current_user_id()) << '\n';
                shutdown();
                return 0;
            }

            lobby_manager_ = std::make_unique<LobbyManager>();
            steam_transport_ = std::make_unique<SteamTransport>();
            signal_guard_ = std::make_unique<ConsoleSignalGuard>(stop_requested_);
            configure_callbacks();
            start_io_threads();

            if (options.command == Command::host) {
                start_host();
            } else if (options.command == Command::client) {
                start_client();
            } else {
                throw std::logic_error("Unsupported runtime command");
            }

            main_loop();
            const int result = exit_code_;
            shutdown();
            return result;
        } catch (...) {
            shutdown();
            throw;
        }
    }

  private:
    struct PendingTransportClose {
        HSteamNetConnection connection{k_HSteamNetConnection_Invalid};
        int reason{};
        std::string message;
    };

    void configure_callbacks() {
        steam_runtime_->set_lobby_join_handler([this](const std::uint64_t lobby_id) {
            if (options_.command == Command::client) {
                request_client_join(lobby_id);
            }
        });
        lobby_manager_->set_membership_handler(
            [this](const std::uint64_t steam_id, const bool joined) {
                spdlog::info("Lobby member {} {}", steam_runtime_->user_label(steam_id),
                             joined ? "joined" : "left");
                if (!joined) {
                    close_session_for_member(steam_id);
                }
            });
        steam_transport_->set_event_handler(
            [this](const TransportEvent& event) { handle_transport_event(event); });
    }

    void start_io_threads() {
        work_guard_.emplace(asio::make_work_guard(io_context_));
        constexpr std::size_t io_thread_count = 2U;
        io_threads_.reserve(io_thread_count);
        for (std::size_t index = 0; index < io_thread_count; ++index) {
            io_threads_.emplace_back([this] {
                try {
                    io_context_.run();
                } catch (const std::exception& error) {
                    std::scoped_lock lock{async_error_mutex_};
                    if (async_error_.empty()) {
                        async_error_ = std::string{"I/O thread failed: "} + error.what();
                    }
                    stop_requested_ = true;
                }
            });
        }
    }

    void start_host() {
        session_nonce_ = generate_session_nonce();
        const LobbyMetadata metadata{
            .project_id = config_.expected_project_id,
            .protocol_version = std::to_string(TunnelProtocol::version),
            .application_version = std::string{application_version},
            .tunnel_type = "tcp",
            .host_steam_id = steam_runtime_->current_user_id(),
            .session_status = "waiting",
            .session_nonce = encode_session_nonce(session_nonce_),
            .max_clients = config_.max_clients,
        };

        steam_transport_->set_authorization_handler([this](const std::uint64_t remote_id) {
            const bool authorized = lobby_manager_->lobby_id() != 0U &&
                                    remote_id != steam_runtime_->current_user_id() &&
                                    lobby_manager_->is_member(remote_id) &&
                                    steam_transport_->connection_count() < config_.max_clients;
            spdlog::info("P2P request from Steam user {}: {}",
                         steam_runtime_->user_label(remote_id),
                         authorized ? "authorized" : "rejected");
            return authorized;
        });

        std::cout << "Steam P2P Tunnel " << application_version << '\n'
                  << "Mode: Host\n"
                  << "Steam AppID: " << config_.steam_app_id << " (Spacewar)\n"
                  << "Steam user: " << steam_runtime_->user_label(steam_runtime_->current_user_id())
                  << '\n'
                  << "Target TCP server: " << config_.target_host << ':' << config_.target_port
                  << '\n';

        lobby_manager_->create_lobby(metadata, [this](const std::uint64_t lobby_id,
                                                      std::string error) {
            if (!error.empty()) {
                fail(std::move(error));
                return;
            }
            try {
                steam_transport_->start_listener(config_.steam_virtual_port);
                std::cout << "Lobby created: " << lobby_id << '\n' << "Waiting for clients...\n";
                spdlog::info("Lobby {} created for up to {} clients", lobby_id,
                             config_.max_clients);
                if (!lobby_manager_->invite_friends()) {
                    spdlog::warn("Steam Overlay invitation dialog was not opened");
                }
            } catch (const std::exception& exception) {
                fail(exception.what());
            }
        });
    }

    void start_client() {
        std::cout << "Steam P2P Tunnel " << application_version << '\n'
                  << "Mode: Client\n"
                  << "Steam AppID: " << config_.steam_app_id << " (Spacewar)\n"
                  << "Waiting for a Steam invitation or Lobby ID...\n";
        if (options_.lobby_id) {
            request_client_join(*options_.lobby_id);
        } else {
            prompt_for_lobby_id();
        }
    }

    void request_client_join(const std::uint64_t lobby_id) {
        if (lobby_id == 0U || join_in_progress_ || lobby_manager_->lobby_id() != 0U) {
            return;
        }
        join_in_progress_ = true;
        lobby_input_.clear();
        spdlog::info("Joining Lobby {}", lobby_id);
        lobby_manager_->join_lobby(
            lobby_id, [this](const std::uint64_t joined_lobby, std::string error) {
                join_in_progress_ = false;
                if (!error.empty()) {
                    fail(std::move(error));
                    return;
                }
                try {
                    const LobbyMetadata actual = lobby_manager_->metadata();
                    LobbyMetadata expected{
                        .project_id = config_.expected_project_id,
                        .protocol_version = std::to_string(TunnelProtocol::version),
                        .application_version = std::string{application_version},
                        .tunnel_type = "tcp",
                        .host_steam_id = lobby_manager_->owner_id(),
                        .session_status = {},
                        .session_nonce = {},
                        .max_clients = 0,
                    };
                    const MetadataValidationResult validation =
                        validate_lobby_metadata(actual, expected);
                    if (!validation.valid || actual.host_steam_id != lobby_manager_->owner_id()) {
                        lobby_manager_->leave_lobby();
                        fail(validation.valid ? "Lobby owner does not match host_steam_id"
                                              : validation.error);
                        return;
                    }

                    session_nonce_ = decode_session_nonce(actual.session_nonce);
                    client_host_id_ = actual.host_steam_id;
                    client_lobby_id_ = joined_lobby;
                    spdlog::info("Lobby {} metadata validated; Host Steam user {}", joined_lobby,
                                 steam_runtime_->user_label(client_host_id_));
                    reset_pop_fallback();
                    start_client_connection();
                } catch (const std::exception& exception) {
                    lobby_manager_->leave_lobby();
                    fail(exception.what());
                }
            });
    }

    void
    start_client_connection(const std::optional<RelayPopCandidate>& forced_pop = std::nullopt) {
        if (client_host_id_ == 0U) {
            throw std::logic_error("Cannot connect before validating the Lobby owner");
        }
        if (forced_pop) {
            steam_transport_->force_relay_cluster(forced_pop->code);
        } else {
            steam_transport_->force_relay_cluster({});
        }
        client_connection_ = steam_transport_->connect(client_host_id_, config_.steam_virtual_port);
        next_reconnect_.reset();
        spdlog::info("Started P2P connection {} to Host {} using {} routing{}", client_connection_,
                     steam_runtime_->user_label(client_host_id_),
                     forced_pop ? "forced POP" : "automatic Steam",
                     forced_pop ? " " + forced_pop->code + " (direct ping " +
                                      std::to_string(forced_pop->direct_ping_ms) + " ms)"
                                : std::string{});
    }

    void handle_transport_event(const TransportEvent& event) {
        const std::string remote_label = steam_runtime_->user_label(event.remote_steam_id);
        if (event.type == TransportEvent::Type::connecting) {
            spdlog::info("Accepting P2P connection {} from {} (state {} -> {})", event.connection,
                         remote_label, steam_connection_state_name(event.old_state),
                         steam_connection_state_name(event.state));
            return;
        }
        if (event.type == TransportEvent::Type::connected) {
            spdlog::info(
                "P2P connection {} with {} is connected (state {} -> {}, relay POP {}, remote "
                "POP {})",
                event.connection, remote_label, steam_connection_state_name(event.old_state),
                steam_connection_state_name(event.state), pop_label(event.relay_pop),
                pop_label(event.remote_pop));
            if (options_.command == Command::host) {
                create_host_session(event.connection, event.remote_steam_id);
            } else if (event.connection == client_connection_ &&
                       event.remote_steam_id == client_host_id_) {
                create_client_session(event.connection, event.remote_steam_id);
            } else {
                steam_transport_->close_connection(
                    event.connection, k_ESteamNetConnectionEnd_App_Generic,
                    "Connection does not match the validated Lobby owner");
                disconnect_session(event.connection,
                                   "Connection does not match the validated Lobby owner", false);
                fail("P2P connection does not match the validated Lobby owner");
            }
            return;
        }
        if (event.type == TransportEvent::Type::disconnected) {
            spdlog::warn(
                "P2P connection {} with {} failed (state {} -> {}, end_reason {} ({}), debug: "
                "{}, relay POP {}, remote POP {}, details: {})",
                event.connection, remote_label, steam_connection_state_name(event.old_state),
                steam_connection_state_name(event.state), event.end_reason,
                steam_connection_end_name(event.end_reason), diagnostic_text(event.debug_message),
                pop_label(event.relay_pop), pop_label(event.remote_pop),
                diagnostic_text(event.detailed_status));
            disconnect_session(event.connection,
                               event.debug_message.empty() ? "Steam P2P connection closed"
                                                           : event.debug_message,
                               true);
        }
    }

    TunnelSessionOptions make_session_options(const SessionRole role,
                                              const std::uint64_t remote_steam_id) const {
        return {
            .role = role,
            .remote_steam_id = remote_steam_id,
            .application_version =
                {
                    application_version_major,
                    application_version_minor,
                    application_version_patch,
                },
            .session_nonce = session_nonce_,
            .target_host = config_.target_host,
            .target_port = config_.target_port,
            .handshake_timeout = std::chrono::seconds{config_.handshake_timeout_seconds},
            .idle_timeout = std::chrono::seconds{config_.idle_timeout_seconds},
            .queue_limit_bytes = static_cast<std::size_t>(config_.send_queue_limit_bytes),
        };
    }

    std::shared_ptr<TunnelSession> make_session(const SessionRole role,
                                                const HSteamNetConnection connection,
                                                const std::uint64_t remote_steam_id) {
        const std::string remote_label = steam_runtime_->user_label(remote_steam_id);
        auto session = std::make_shared<TunnelSession>(
            io_context_, make_session_options(role, remote_steam_id),
            [this, connection](const std::span<const std::byte> wire) {
                steam_transport_->send(connection, wire);
            },
            [this, connection] { return steam_transport_->pending_reliable_bytes(connection); },
            [this, connection](const int reason, std::string message) {
                std::scoped_lock lock{pending_close_mutex_};
                pending_transport_closes_.push_back(PendingTransportClose{
                    .connection = connection,
                    .reason = reason,
                    .message = std::move(message),
                });
            },
            [remote_label](const SessionState state, const std::string& reason) {
                spdlog::info("Session {} state {}: {}", remote_label, state_name(state), reason);
            });
        session->start();
        return session;
    }

    void create_host_session(const HSteamNetConnection connection,
                             const std::uint64_t remote_steam_id) {
        if (sessions_.contains(connection)) {
            return;
        }
        if (!lobby_manager_->is_member(remote_steam_id) ||
            sessions_.size() >= config_.max_clients) {
            steam_transport_->close_connection(connection, k_ESteamNetConnectionEnd_App_Generic,
                                               "Client is no longer authorized or Host is full");
            return;
        }
        sessions_.emplace(connection, make_session(SessionRole::host, connection, remote_steam_id));
        spdlog::info("Created Host TunnelSession for Steam user {}",
                     steam_runtime_->user_label(remote_steam_id));
    }

    void create_client_session(const HSteamNetConnection connection,
                               const std::uint64_t remote_steam_id) {
        if (sessions_.contains(connection)) {
            return;
        }
        const std::shared_ptr<TunnelSession> session =
            make_session(SessionRole::client, connection, remote_steam_id);
        sessions_.emplace(connection, session);

        tcp_server_ = std::make_shared<TcpServer>(io_context_);
        const std::weak_ptr<TunnelSession> weak_session = session;
        const std::uint16_t selected_port = tcp_server_->start(
            config_.client_bind_host, config_.client_port_range_start,
            config_.client_port_range_end, options_.local_port,
            [weak_session](asio::ip::tcp::socket socket) mutable {
                const std::shared_ptr<TunnelSession> active_session = weak_session.lock();
                if (!active_session ||
                    !active_session->try_attach_client_socket(std::move(socket))) {
                    spdlog::warn("Rejected an additional local TCP connection");
                }
            });

        client_reconnect_attempt_ = 0U;
        pop_fallback_active_ = false;
        pop_discovery_deadline_.reset();
        next_pop_attempt_.reset();
        pop_candidates_.clear();
        pop_candidate_index_ = 0U;
        std::cout << "Connected to lobby: " << client_lobby_id_ << '\n'
                  << "Connected to host: " << steam_runtime_->user_label(client_host_id_) << '\n'
                  << "Local port selected: " << selected_port << '\n'
                  << "Local TCP server address: " << config_.client_bind_host << ':'
                  << selected_port << '\n'
                  << "Tunnel is ready. Keep this terminal open.\n";
        spdlog::info("Client listener selected {}:{}", config_.client_bind_host, selected_port);
    }

    void disconnect_session(const HSteamNetConnection connection, const std::string& reason,
                            const bool allow_client_reconnect) {
        const auto iterator = sessions_.find(connection);
        if (iterator != sessions_.end()) {
            const TunnelSessionStatistics stats = iterator->second->statistics();
            spdlog::info("Session {} closed: {}; TCP->Steam {}, Steam->TCP {} bytes",
                         steam_runtime_->user_label(iterator->second->remote_steam_id()), reason,
                         stats.tcp_to_steam_bytes, stats.steam_to_tcp_bytes);
            iterator->second->transport_disconnected(reason);
            sessions_.erase(iterator);
        }

        if (options_.command == Command::client && connection == client_connection_) {
            client_connection_ = k_HSteamNetConnection_Invalid;
            if (tcp_server_) {
                tcp_server_->stop();
                tcp_server_.reset();
            }
            if (allow_client_reconnect && !stop_requested_) {
                if (pop_fallback_active_) {
                    schedule_next_pop_attempt();
                } else {
                    schedule_client_reconnect();
                }
            }
        }
    }

    void close_session_for_member(const std::uint64_t remote_id) {
        const bool owner_left = options_.command == Command::client && remote_id == client_host_id_;
        for (auto iterator = sessions_.begin(); iterator != sessions_.end(); ++iterator) {
            if (iterator->second->remote_steam_id() == remote_id) {
                const HSteamNetConnection connection = iterator->first;
                steam_transport_->close_connection(connection, k_ESteamNetConnectionEnd_App_Generic,
                                                   "Steam user left the active Lobby");
                disconnect_session(connection, "Steam user left the active Lobby", false);
                if (owner_left) {
                    fail("Lobby owner left the Lobby");
                }
                return;
            }
        }
        if (owner_left) {
            fail("Lobby owner left the Lobby");
        }
    }

    void schedule_client_reconnect() {
        if (client_reconnect_attempt_ >= reconnect_delays.size()) {
            begin_pop_fallback();
            return;
        }
        const auto delay = reconnect_delays[client_reconnect_attempt_++];
        next_reconnect_ = std::chrono::steady_clock::now() + delay;
        spdlog::warn("P2P reconnect attempt {} scheduled in {} seconds", client_reconnect_attempt_,
                     delay.count());
    }

    void reset_pop_fallback() {
        pop_fallback_active_ = false;
        pop_discovery_deadline_.reset();
        next_pop_attempt_.reset();
        pop_candidates_.clear();
        pop_candidate_index_ = 0U;
        steam_transport_->force_relay_cluster({});
    }

    void begin_pop_fallback() {
        if (pop_fallback_active_) {
            schedule_next_pop_attempt();
            return;
        }
        pop_fallback_active_ = true;
        next_reconnect_.reset();
        pop_candidates_.clear();
        pop_candidate_index_ = 0U;
        pop_discovery_deadline_ = std::chrono::steady_clock::now() + pop_discovery_timeout;
        steam_transport_->prepare_relay_pop_discovery();
        spdlog::warn(
            "Automatic P2P connection and three reconnect attempts failed; discovering Steam "
            "relay POPs for up to {} fallback attempts",
            config_.pop_fallback_attempts);
    }

    void discover_pop_candidates() {
        const RelayNetworkStatus status = steam_transport_->relay_network_status();
        spdlog::info(
            "Steam relay status: availability {} ({}), network config {} ({}), any relay {} "
            "({}), ping measurement {}, debug: {}",
            steam_networking_availability_name(status.availability),
            static_cast<int>(status.availability),
            steam_networking_availability_name(status.network_config),
            static_cast<int>(status.network_config),
            steam_networking_availability_name(status.any_relay),
            static_cast<int>(status.any_relay),
            status.ping_measurement_in_progress ? "in progress" : "complete",
            diagnostic_text(status.debug_message));

        pop_candidates_ = steam_transport_->ranked_relay_pops();
        const std::size_t limit = std::min(pop_candidates_.size(),
                                           static_cast<std::size_t>(config_.pop_fallback_attempts));
        pop_candidates_.resize(limit);
        pop_discovery_deadline_.reset();

        if (pop_candidates_.empty()) {
            fail("Steam returned no directly reachable relay POP clusters for P2P fallback");
            return;
        }

        std::ostringstream summary;
        for (std::size_t index = 0; index < pop_candidates_.size(); ++index) {
            if (index != 0U) {
                summary << ", ";
            }
            summary << pop_candidates_[index].code << '=' << pop_candidates_[index].direct_ping_ms
                    << "ms";
        }
        spdlog::info("Selected {} best reachable Steam relay POP candidates: {}",
                     pop_candidates_.size(), summary.str());
        start_next_pop_connection();
    }

    void start_next_pop_connection() {
        next_pop_attempt_.reset();
        if (pop_candidate_index_ >= pop_candidates_.size()) {
            fail("P2P connection could not be restored after automatic retries and " +
                 std::to_string(pop_candidate_index_) + " forced POP fallback attempts");
            return;
        }

        const RelayPopCandidate candidate = pop_candidates_[pop_candidate_index_++];
        spdlog::warn("Starting forced POP fallback attempt {}/{} through {} (direct ping {} ms)",
                     pop_candidate_index_, pop_candidates_.size(), candidate.code,
                     candidate.direct_ping_ms);
        try {
            start_client_connection(candidate);
        } catch (const std::exception& error) {
            spdlog::error("Could not start forced POP fallback through {}: {}", candidate.code,
                          error.what());
            schedule_next_pop_attempt();
        }
    }

    void schedule_next_pop_attempt() {
        if (pop_candidate_index_ >= pop_candidates_.size()) {
            fail("P2P connection could not be restored after automatic retries and " +
                 std::to_string(pop_candidate_index_) + " forced POP fallback attempts");
            return;
        }
        next_pop_attempt_ = std::chrono::steady_clock::now() + pop_retry_delay;
        spdlog::warn("Next forced POP fallback attempt scheduled in {} second",
                     pop_retry_delay.count());
    }

    void poll_pop_fallback() {
        const auto now = std::chrono::steady_clock::now();
        if (pop_discovery_deadline_) {
            const RelayNetworkStatus status = steam_transport_->relay_network_status();
            const bool ready = status.availability == k_ESteamNetworkingAvailability_Current &&
                               !status.ping_measurement_in_progress;
            if (ready || now >= *pop_discovery_deadline_) {
                discover_pop_candidates();
            }
            return;
        }
        if (next_pop_attempt_ && now >= *next_pop_attempt_) {
            start_next_pop_connection();
        }
    }

    void poll_client_reconnect() {
        if (!next_reconnect_ || std::chrono::steady_clock::now() < *next_reconnect_) {
            return;
        }
        next_reconnect_.reset();
        try {
            start_client_connection();
        } catch (const std::exception& error) {
            spdlog::error("P2P reconnect attempt failed: {}", error.what());
            schedule_client_reconnect();
        }
    }

    void drain_transport_close_requests() {
        std::vector<PendingTransportClose> pending;
        {
            std::scoped_lock lock{pending_close_mutex_};
            pending.swap(pending_transport_closes_);
        }
        for (PendingTransportClose& request : pending) {
            steam_transport_->close_connection(request.connection, request.reason, request.message);
            disconnect_session(request.connection, request.message, true);
        }
    }

    void drain_messages() {
        constexpr std::size_t batch_size = 64U;
        constexpr std::size_t max_batches_per_tick = 4U;
        for (std::size_t batch = 0; batch < max_batches_per_tick; ++batch) {
            std::vector<TransportMessage> messages = steam_transport_->receive_messages(batch_size);
            for (TransportMessage& message : messages) {
                const auto session = sessions_.find(message.connection);
                if (session != sessions_.end()) {
                    session->second->receive_wire_message(message.data);
                } else {
                    steam_transport_->close_connection(
                        message.connection, k_ESteamNetConnectionEnd_App_Generic,
                        "Message arrived without an active TunnelSession");
                }
            }
            if (messages.size() < batch_size) {
                break;
            }
        }
    }

    void prompt_for_lobby_id() {
        if (!lobby_prompt_visible_) {
            std::cout << "Enter Lobby ID: " << std::flush;
            lobby_prompt_visible_ = true;
        }
    }

    void poll_console_input() {
        if (options_.command != Command::client || join_in_progress_ ||
            lobby_manager_->lobby_id() != 0U) {
            return;
        }
        prompt_for_lobby_id();
        while (_kbhit() != 0) {
            const int character = _getch();
            if (character == 0 || character == 0xE0) {
                static_cast<void>(_getch());
                continue;
            }
            if (character >= '0' && character <= '9') {
                if (lobby_input_.size() < 20U) {
                    lobby_input_.push_back(static_cast<char>(character));
                    std::cout << static_cast<char>(character) << std::flush;
                }
                continue;
            }
            if (character == '\b' && !lobby_input_.empty()) {
                lobby_input_.pop_back();
                std::cout << "\b \b" << std::flush;
                continue;
            }
            if (character == '\r') {
                std::cout << '\n';
                lobby_prompt_visible_ = false;
                std::uint64_t lobby_id{};
                const auto [end, error] = std::from_chars(
                    lobby_input_.data(), lobby_input_.data() + lobby_input_.size(), lobby_id);
                const bool valid = error == std::errc{} &&
                                   end == lobby_input_.data() + lobby_input_.size() &&
                                   lobby_id != 0U;
                lobby_input_.clear();
                if (valid) {
                    request_client_join(lobby_id);
                } else {
                    std::cerr << "Invalid Lobby ID.\n";
                    prompt_for_lobby_id();
                }
            }
        }
    }

    void main_loop() {
        while (!stop_requested_) {
            steam_runtime_->run_callbacks();
            drain_transport_close_requests();
            drain_messages();
            poll_client_reconnect();
            poll_pop_fallback();
            poll_console_input();
            std::this_thread::sleep_for(main_loop_interval);
        }

        std::scoped_lock lock{async_error_mutex_};
        if (!async_error_.empty()) {
            fail(async_error_);
        }
    }

    void fail(std::string message) {
        if (exit_code_ == 0) {
            exit_code_ = 1;
            fatal_error_ = std::move(message);
            spdlog::critical("{}", fatal_error_);
            std::cerr << "Critical error: " << fatal_error_ << '\n';
        }
        stop_requested_ = true;
    }

    void shutdown() noexcept {
        if (shutdown_started_) {
            return;
        }
        shutdown_started_ = true;
        stop_requested_ = true;

        if (tcp_server_) {
            tcp_server_->stop();
        }
        for (auto& [connection, session] : sessions_) {
            static_cast<void>(connection);
            session->stop();
        }
        if (steam_transport_) {
            steam_transport_->shutdown();
        }
        if (lobby_manager_) {
            lobby_manager_->leave_lobby();
        }

        if (work_guard_) {
            work_guard_->reset();
            work_guard_.reset();
        }
        io_context_.stop();
        io_threads_.clear();

        sessions_.clear();
        tcp_server_.reset();
        steam_transport_.reset();
        lobby_manager_.reset();
        steam_runtime_.reset();
        signal_guard_.reset();

        if (logging_initialized_) {
            spdlog::info("Steam P2P Tunnel stopped");
            shutdown_logging();
            logging_initialized_ = false;
        }
    }

    bool run_called_{};
    bool shutdown_started_{};
    bool logging_initialized_{};
    CliOptions options_;
    AppConfig config_;
    std::atomic_bool stop_requested_{};
    int exit_code_{};
    std::string fatal_error_;

    asio::io_context io_context_;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>> work_guard_;
    std::vector<std::jthread> io_threads_;
    std::mutex async_error_mutex_;
    std::string async_error_;

    std::unique_ptr<SteamRuntime> steam_runtime_;
    std::unique_ptr<LobbyManager> lobby_manager_;
    std::unique_ptr<SteamTransport> steam_transport_;
    std::unique_ptr<ConsoleSignalGuard> signal_guard_;
    std::shared_ptr<TcpServer> tcp_server_;
    std::unordered_map<HSteamNetConnection, std::shared_ptr<TunnelSession>> sessions_;

    SessionNonce session_nonce_{};
    HSteamNetConnection client_connection_{k_HSteamNetConnection_Invalid};
    std::uint64_t client_host_id_{};
    std::uint64_t client_lobby_id_{};
    std::size_t client_reconnect_attempt_{};
    std::optional<std::chrono::steady_clock::time_point> next_reconnect_;
    bool pop_fallback_active_{};
    std::optional<std::chrono::steady_clock::time_point> pop_discovery_deadline_;
    std::optional<std::chrono::steady_clock::time_point> next_pop_attempt_;
    std::vector<RelayPopCandidate> pop_candidates_;
    std::size_t pop_candidate_index_{};
    bool join_in_progress_{};
    bool lobby_prompt_visible_{};
    std::string lobby_input_;

    std::mutex pending_close_mutex_;
    std::vector<PendingTransportClose> pending_transport_closes_;
};

Application::Application() : impl_{std::make_unique<Impl>()} {}

Application::~Application() = default;

int Application::run(const CliOptions& options) { return impl_->run(options); }

} // namespace steam_tunnel
