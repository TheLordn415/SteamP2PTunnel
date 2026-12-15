#include "steam_tunnel/application.hpp"

#include "steam_tunnel/client_listeners.hpp"
#include "steam_tunnel/config.hpp"
#include "steam_tunnel/desktop_shell.hpp"
#include "steam_tunnel/lobby_manager.hpp"
#include "steam_tunnel/log_actions.hpp"
#include "steam_tunnel/logging.hpp"
#include "steam_tunnel/receive_loop.hpp"
#include "steam_tunnel/runtime_paths.hpp"
#include "steam_tunnel/session_event_logger.hpp"
#include "steam_tunnel/session_nonce.hpp"
#include "steam_tunnel/status_http_server.hpp"
#include "steam_tunnel/status_page_opener.hpp"
#include "steam_tunnel/status_snapshot.hpp"
#include "steam_tunnel/steam_runtime.hpp"
#include "steam_tunnel/steam_transport.hpp"
#include "steam_tunnel/tunnel_session.hpp"
#include "steam_tunnel/update_checker.hpp"
#include "steam_tunnel/version.hpp"

#include <asio/executor_work_guard.hpp>
#include <asio/io_context.hpp>

#include <Windows.h>
#include <conio.h>
#include <nlohmann/json.hpp>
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
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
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
constexpr auto status_snapshot_interval = std::chrono::seconds{1};
constexpr auto lobby_health_interval = std::chrono::seconds{1};
constexpr auto diagnostics_sample_interval = std::chrono::milliseconds{50};
constexpr auto diagnostics_log_interval = std::chrono::seconds{1};
constexpr std::size_t receive_batch_size = 64U;
constexpr std::size_t receive_max_batches = 4U;

using DiagnosticClock = std::chrono::steady_clock;
using DiagnosticTime = std::chrono::microseconds;

enum class LoopStage : std::size_t {
    desktop,
    commands,
    steam_callbacks,
    session_reset,
    requests,
    receive_call,
    receive_dispatch,
    steam_sample,
    reporting,
    maintenance,
    status,
    console,
    sleep_overrun,
    count
};

constexpr auto loop_stage_names = std::to_array<std::string_view>(
    {"desktop", "commands", "steam_callbacks", "session_reset", "requests", "receive_call",
     "receive_dispatch", "steam_sample", "reporting", "maintenance", "status", "console",
     "sleep_overrun"});
static_assert(loop_stage_names.size() == static_cast<std::size_t>(LoopStage::count));

using LoopStageSamples = std::array<LatencySamples, loop_stage_names.size()>;

struct ReceiveDiagnosticSamples {
    LoopStageSamples stages;
    LatencySamples poll_gap;
    LatencySamples sleep;
    std::optional<bool> high_resolution_timer;
    std::size_t polls{};
    std::size_t empty_polls{};
    std::size_t full_polls{};
    std::size_t messages{};
    std::size_t routed_messages{};
    std::size_t drain_limit_hits{};
};

struct ReceiveDiagnostics {
    ReceiveDiagnosticSamples samples;
    std::optional<DiagnosticClock::time_point> last_poll;
    std::optional<std::size_t> previous_messages;
    std::string_view longest_stage{"none"};
    DiagnosticTime longest_stage_time{};

    void record(LoopStage stage, DiagnosticTime elapsed) noexcept {
        const auto index = static_cast<std::size_t>(stage);
        samples.stages[index].add(elapsed);
        if (elapsed > longest_stage_time) {
            longest_stage = loop_stage_names[index];
            longest_stage_time = elapsed;
        }
    }

    ReceivePollContext record_poll(const TransportReceiveBatch& batch, std::size_t limit) noexcept {
        const auto started = *batch.started_at;
        const auto call = std::chrono::duration_cast<DiagnosticTime>(*batch.finished_at - started);
        const auto gap =
            last_poll
                ? std::optional{std::chrono::duration_cast<DiagnosticTime>(started - *last_poll)}
                : std::nullopt;
        const ReceivePollContext context{gap,
                                         call,
                                         batch.clock_sample,
                                         batch.sdk_message_count,
                                         previous_messages,
                                         longest_stage,
                                         longest_stage_time};
        last_poll = started;
        previous_messages = batch.sdk_message_count;
        longest_stage = "none";
        longest_stage_time = {};
        record(LoopStage::receive_call, call);
        if (gap)
            samples.poll_gap.add(*gap);
        ++samples.polls;
        samples.empty_polls += batch.sdk_message_count == 0;
        samples.full_polls += batch.sdk_message_count == limit;
        samples.messages += batch.sdk_message_count;
        return context;
    }
};

struct SteamLatencySamples {
    std::optional<int> rtt_ms;
    LatencySamples rtt;
    LatencySamples send_queue;
    LatencySamples udp_send_queue;
    std::string_view udp_queue_mode{"n/a"};
    std::size_t pending_bytes_peak{};
    std::size_t pending_unreliable_bytes_peak{};
    std::size_t unacked_bytes_peak{};
    int send_rate_bytes_per_second{};
    int send_rate_min{};
    int send_rate_max{};
    float incoming_rate_peak{};
    float outgoing_rate_peak{};
    std::optional<float> local_quality_min;
    std::optional<float> remote_quality_min;
    std::string relay;
    std::string remote_pop;
    std::string_view route{"unknown"};
};

std::string duration_ms(const DiagnosticTime time) {
    const auto milliseconds = std::chrono::duration<double, std::milli>(time);
    return spdlog::fmt_lib::format("{:.2f}", milliseconds.count());
}

std::string latency_ms(const LatencySamples& samples) {
    return samples.count == 0 ? "n/a" : duration_ms(samples.peak);
}

std::string average_latency_ms(const LatencySamples& samples) {
    return samples.count == 0
               ? "n/a"
               : duration_ms(samples.total / static_cast<DiagnosticTime::rep>(samples.count));
}

std::int64_t current_unix_ms() noexcept {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string optional_number(const std::optional<std::size_t> value) {
    return value ? std::to_string(*value) : "n/a";
}

std::string quality_percent(const std::optional<float> quality) {
    return quality ? spdlog::fmt_lib::format("{:.2f}", *quality * 100.0F) : "n/a";
}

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
        role_ = options.command;
        gui_mode_ = options.command == Command::gui;
        config_path_ = resolve_runtime_paths(options.config_path).config;

        if (options.command == Command::version) {
            std::cout << "Steam P2P Tunnel " << application_version << '\n';
            return 0;
        }

        if (gui_mode_) {
            desktop_shell_ = std::make_unique<DesktopShell>(
                [this](const std::uint64_t lobby_id) {
                    explicit_browser_open_pending_ = true;
                    if (lobby_id != 0U)
                        receive_invitation(lobby_id);
                },
                [this] { stop_requested_ = true; });
            if (!desktop_shell_->start(options.lobby_id.value_or(0)))
                return 0;
        }

        const RuntimePaths paths = resolve_runtime_paths(options.config_path);
        create_default_config_if_missing(paths.config);
        config_ = load_config(paths.config);
        saved_config_ = config_;
        if (desktop_shell_)
            desktop_shell_->set_language(config_.language);
        if (options.target_host) {
            config_.target_host = *options.target_host;
        }
        if (options.target_port) {
            config_.target_port = *options.target_port;
        }
        validate_config(config_);

        log_file_ = initialize_logging(config_.log_level);
        logging_initialized_ = true;
        diagnostics_logger_ =
            std::make_unique<spdlog::logger>("network-latency", log_file_->sink());
        diagnostics_logger_->set_level(spdlog::level::info);
        log_actions_ = std::make_unique<LogActions>(log_file_);
        spdlog::info("Starting Steam P2P Tunnel {}", application_version);
        if (config_.tcp_latency_diagnostics)
            set_latency_diagnostics(true);
        if (desktop_shell_ && !desktop_shell_->tray_available())
            spdlog::warn("Windows Explorer did not accept the tray icon; use the browser to quit");

        try {
            if (gui_mode_) {
                static_cast<void>(request_update_check(true));
                publish_status_snapshot();
                start_status_page(paths.status_web_root);
            }
            try {
                initialize_steam();
            } catch (const std::exception& error) {
                if (!gui_mode_)
                    throw;
                last_error_code_ = "steam_unavailable";
                last_error_detail_ = error.what();
            }
            if (steam_runtime_) {
                spdlog::info("Steam AppID: {} (Spacewar)", steam_runtime_->app_id());
                spdlog::info("Steam user: {}",
                             steam_runtime_->user_label(steam_runtime_->current_user_id()));
                spdlog::warn("This prototype runs in the Spacewar AppID 480 context");

                if (options.command == Command::check_steam) {
                    std::cout << "Steam is available. AppID: " << steam_runtime_->app_id()
                              << ", Steam user: "
                              << steam_runtime_->user_label(steam_runtime_->current_user_id())
                              << '\n';
                    shutdown();
                    return 0;
                }
            }
            if (!gui_mode_)
                signal_guard_ = std::make_unique<ConsoleSignalGuard>(stop_requested_);
            publish_status_snapshot();
            if (!gui_mode_)
                start_status_page(paths.status_web_root);
            start_io_threads();

            if (options.command == Command::host) {
                start_host();
            } else if (options.command == Command::client) {
                start_client();
            } else if (options.command != Command::gui) {
                throw std::logic_error("Unsupported runtime command");
            }

            if (gui_mode_) {
                phase_ = "choose";
                if (options.lobby_id)
                    receive_invitation(*options.lobby_id);
                schedule_status_page_open();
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

    struct CachedNickname {
        std::string value;
        std::chrono::steady_clock::time_point refresh_after{};
    };

    struct LobbyHealth {
        std::uint64_t lobby_id{};
        std::uint64_t expected_owner_id{};
        std::uint64_t actual_owner_id{};
        std::vector<std::uint64_t> members;
        LobbyOwnershipStatus status{LobbyOwnershipStatus::inactive};
    };

    void initialize_steam() {
        if (steam_runtime_)
            return;
        const auto paths = resolve_runtime_paths(options_.config_path);
        auto runtime = std::make_unique<SteamRuntime>(paths.steam_app_id, AppConfig::steam_app_id);
        auto lobby = std::make_unique<LobbyManager>();
        auto transport = std::make_unique<SteamTransport>();
        transport->set_queue_limit(effective_queue_limit(config_));
        steam_runtime_ = std::move(runtime);
        lobby_manager_ = std::move(lobby);
        steam_transport_ = std::move(transport);
        configure_callbacks();
        last_error_code_.clear();
        last_error_detail_.clear();
    }

    void stop_session() {
        session_reset_pending_ = false;
        invitations_.begin_lobby(0);
        friend_list_ = {};
        published_friends_.store({});
        stop_receive_thread();
        // Drain cancellation handlers before reusing ports or destroying transport callbacks.
        client_delivery_.store({});
        if (client_listeners_)
            client_listeners_->stop();
        for (const auto& [connection, session] : sessions_) {
            static_cast<void>(connection);
            session->stop();
        }
        if (work_guard_)
            work_guard_->reset();
        io_threads_.clear();
        work_guard_.reset();
        if (saved_config_.tcp_latency_diagnostics)
            for (const auto& [connection, session] : sessions_)
                log_session_latency(connection, *session);
        sessions_.clear();
        client_listeners_.reset();
        if (steam_transport_)
            steam_transport_->shutdown();
        if (lobby_manager_)
            lobby_manager_->leave_lobby();
        if (steam_runtime_)
            SteamFriends()->ClearRichPresence();
        {
            std::scoped_lock lock{pending_close_mutex_};
            pending_transport_closes_.clear();
        }
        {
            std::scoped_lock lock{pending_ready_mutex_};
            pending_client_ready_.clear();
        }
        {
            std::scoped_lock lock{pending_kick_mutex_};
            pending_kicks_.clear();
        }
        client_connection_ = k_HSteamNetConnection_Invalid;
        client_lobby_id_ = 0;
        client_host_id_ = 0;
        client_reconnect_attempt_ = 0;
        next_reconnect_.reset();
        pop_fallback_active_ = false;
        pop_discovery_deadline_.reset();
        next_pop_attempt_.reset();
        pop_candidates_.clear();
        kicked_members_.clear();
        join_in_progress_ = false;
        role_ = Command::gui;
        phase_ = "choose";
        config_ = saved_config_;
        io_context_.restart();
        if (!stop_requested_)
            start_io_threads();
    }

    void receive_invitation(const std::uint64_t lobby_id) {
        if (!steam_runtime_) {
            pending_invite_ = lobby_id;
            phase_ = "client";
            return;
        }
        const auto current_lobby = lobby_manager_->lobby_id();
        if (current_lobby == lobby_id)
            return;
        if (gui_mode_ && (role_ == Command::host || current_lobby != 0U || lobby_manager_->busy() ||
                          join_in_progress_)) {
            pending_invite_ = lobby_id;
            return;
        }
        if (role_ == Command::client || gui_mode_) {
            role_ = Command::client;
            try {
                request_client_join(lobby_id);
            } catch (const std::exception& error) {
                fail(error.what());
            }
        }
    }

    void configure_callbacks() {
        steam_runtime_->set_lobby_join_handler(
            [this](const std::uint64_t lobby_id) { receive_invitation(lobby_id); });
        lobby_manager_->set_membership_handler([this](const LobbyMembershipEvent& event) {
            spdlog::info("Lobby member {} {}", steam_runtime_->user_label(event.steam_id),
                         lobby_membership_change_name(event.change));
            if (!is_lobby_departure(event.change)) {
                return;
            }
            if (event.steam_id == steam_runtime_->current_user_id()) {
                const std::string role = role_ == Command::host ? "Host" : "Client";
                fail("Local " + role + " left Steam Lobby " + std::to_string(event.lobby_id) +
                     " (" + std::string{lobby_membership_change_name(event.change)} +
                     "); ownership may have migrated and the tunnel must be restarted");
                return;
            }
            close_session_for_member(event.steam_id);
        });
        lobby_manager_->set_kick_handler([this](const std::uint64_t steam_id) {
            if (role_ != Command::client || steam_id != steam_runtime_->current_user_id()) {
                return;
            }
            spdlog::warn("Lobby owner removed the local Steam user from the session");
            lobby_manager_->leave_lobby();
            fail("Removed from the Lobby by its owner");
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

    void start_receive_thread() {
        if (receive_thread_.joinable())
            return;
        receive_thread_ = std::jthread([this](std::stop_token stop) {
            try {
                std::size_t iterations{};
                run_receive_loop(stop, [this, stop, &iterations](auto wait) {
                    drain_messages(stop, wait);
                    if (++iterations % 512U == 0)
                        SteamAPI_ReleaseCurrentThreadMemory();
                });
            } catch (const std::exception& error) {
                std::scoped_lock lock{receive_error_mutex_};
                receive_error_ = std::string{"Steam receive thread failed: "} + error.what();
            }
            SteamAPI_ReleaseCurrentThreadMemory();
        });
    }

    void stop_receive_thread() {
        if (receive_thread_.joinable()) {
            receive_thread_.request_stop();
            receive_thread_.join();
        }
        // A new lobby starts with fresh receive counters and no preceding poll.
        receive_diagnostics_ = {};
        std::scoped_lock lock{receive_error_mutex_};
        receive_error_.clear();
    }

    void check_receive_error() {
        std::string error;
        {
            std::scoped_lock lock{receive_error_mutex_};
            error.swap(receive_error_);
        }
        if (!error.empty())
            fail(std::move(error));
    }

    void start_status_page(const std::filesystem::path& web_root) {
        if (!config_.web_ui_enabled && !gui_mode_) {
            spdlog::info("Local status page is disabled");
            return;
        }
        status_http_server_ = std::make_shared<StatusHttpServer>(
            http_io_context_, web_root,
            [this] { return status_snapshot_.load(std::memory_order_acquire); },
            [this](const std::uint64_t steam_id) { return enqueue_kick_request(steam_id); },
            [this](ControlCommand command) { return enqueue_command(std::move(command)); },
            [file = log_file_](std::string_view cursor) { return file->read(cursor); },
            [this] { return published_friends_.load(); });
        std::uint16_t selected_port{};
        try {
            selected_port = status_http_server_->start(config_.web_ui_port);
        } catch (const StatusHttpServerError&) {
            if (!gui_mode_)
                throw;
            selected_port = status_http_server_->start(0);
        }
        http_work_guard_.emplace(asio::make_work_guard(http_io_context_));
        http_thread_ = std::jthread{[this] { http_io_context_.run(); }};
        std::cout << "Status page: http://127.0.0.1:" << selected_port << "/\n";
        spdlog::info("Local status page: http://127.0.0.1:{}/", selected_port);
    }

    void schedule_status_page_open() noexcept {
        if ((!config_.web_ui_enabled && !gui_mode_) || !config_.auto_open_browser ||
            !status_http_server_ || !status_http_server_->running() ||
            status_page_opener_.attempted()) {
            return;
        }
        status_page_open_pending_ = true;
    }

    void drain_status_page_open_request() {
        if (!status_page_open_pending_ && !explicit_browser_open_pending_) {
            return;
        }
        status_page_open_pending_ = false;
        const bool explicit_open = std::exchange(explicit_browser_open_pending_, false);

        if (!status_http_server_ || !status_http_server_->running()) {
            spdlog::warn("Could not open the local status page because its HTTP server stopped");
            return;
        }

        try {
            const StatusPageOpenResult result =
                explicit_open ? status_page_opener_.open(status_http_server_->port())
                              : status_page_opener_.open_once(status_http_server_->port());
            if (!result.attempted) {
                return;
            }
            if (result.opened) {
                spdlog::info("Opened local status page in the default browser: {}", result.url);
            } else {
                spdlog::warn("Could not open local status page {} in the default browser "
                             "(ShellExecuteW error {})",
                             result.url, result.error_code);
            }
        } catch (const std::exception& error) {
            spdlog::warn("Could not open the local status page in the default browser: {}",
                         error.what());
        }
    }

    void fill_control_snapshot(StatusSnapshot& snapshot) const {
        snapshot.pending_lobby_id = pending_invite_;
        snapshot.target_address =
            (config_.target_host.find(':') == std::string::npos ? config_.target_host
                                                                : '[' + config_.target_host + ']') +
            ':' + std::to_string(config_.target_port);
        snapshot.config = saved_config_;
        snapshot.config_revision = config_revision_;
        snapshot.operations = command_results_;
        snapshot.log_operation_busy = log_actions_ && log_actions_->busy();
        snapshot.update = update_checker_.snapshot();
        snapshot.busy = snapshot.busy || !active_command_.empty();
        if (status_http_server_)
            snapshot.ui_url =
                "http://127.0.0.1:" + std::to_string(status_http_server_->port()) + "/";
        if (steam_transport_) {
            nlohmann::json pops = nlohmann::json::array();
            for (const auto& pop : steam_transport_->ranked_relay_pops())
                pops.push_back({{"code", pop.code}, {"ping_ms", pop.direct_ping_ms}});
            snapshot.relays_json = pops.dump();
            snapshot.relay_measuring =
                steam_transport_->relay_network_status().ping_measurement_in_progress;
        }
    }

    bool enqueue_command(ControlCommand command) {
        std::scoped_lock lock{command_mutex_};
        if (stop_requested_ || pending_commands_.size() >= 32U)
            return false;
        if (std::ranges::none_of(pending_commands_,
                                 [&](const auto& c) { return c.id == command.id; }))
            pending_commands_.push_back(std::move(command));
        return true;
    }

    void complete_command(std::string code = {}, std::string detail = {}) {
        if (active_command_.empty())
            return;
        for (auto& result : command_results_) {
            if (result.id == active_command_) {
                result.state = code.empty() ? "succeeded" : "failed";
                result.error_code = std::move(code);
                result.detail = std::move(detail);
                break;
            }
        }
        active_command_.clear();
    }

    std::shared_ptr<StatusHttpServer> prepare_http_port(const AppConfig& next) {
        if (!status_http_server_ || next.web_ui_port == saved_config_.web_ui_port)
            return {};
        const auto paths = resolve_runtime_paths(options_.config_path);
        auto server = std::make_shared<StatusHttpServer>(
            http_io_context_, paths.status_web_root, [this] { return status_snapshot_.load(); },
            [this](std::uint64_t id) { return enqueue_kick_request(id); },
            [this](ControlCommand c) { return enqueue_command(std::move(c)); },
            [file = log_file_](std::string_view cursor) { return file->read(cursor); },
            [this] { return published_friends_.load(); });
        static_cast<void>(server->start(next.web_ui_port));
        return server;
    }

    void persist_settings(const AppConfig& next) {
        if (next == saved_config_)
            return;
        auto server = prepare_http_port(next);
        try {
            save_config(config_path_, next);
        } catch (...) {
            if (server)
                server->stop();
            throw;
        }
        if (server) {
            old_http_servers_.push_back(
                {status_http_server_, std::chrono::steady_clock::now() + std::chrono::seconds{10}});
            status_http_server_ = std::move(server);
        }
        const bool diagnostics_changed = saved_config_.tcp_latency_diagnostics !=
                                         next.tcp_latency_diagnostics;
        saved_config_ = next;
        if (diagnostics_changed)
            set_latency_diagnostics(next.tcp_latency_diagnostics);
        if (desktop_shell_)
            desktop_shell_->set_language(next.language);
        ++config_revision_;
        spdlog::set_level(next.log_level == "warning" ? spdlog::level::warn
                                                      : spdlog::level::from_str(next.log_level));
    }

    bool request_update_check(bool automatic = false) {
        try {
            update_checker_.check(automatic);
            return true;
        } catch (const std::exception& error) {
            spdlog::warn("Unable to start update check: {}", error.what());
            return false;
        }
    }

    void drain_commands() {
        if (log_actions_) {
            for (auto& completed : log_actions_->take_results()) {
                for (auto& result : command_results_)
                    if (result.id == completed.id) {
                        result = std::move(completed);
                        break;
                    }
            }
        }
        std::vector<ControlCommand> commands;
        {
            std::scoped_lock lock{command_mutex_};
            commands.swap(pending_commands_);
        }
        for (auto& command : commands) {
            if (std::ranges::any_of(command_results_,
                                    [&](const auto& r) { return r.id == command.id; }))
                continue;
            if (command.action == ControlAction::check_updates) {
                const bool started = request_update_check();
                command_results_.push_back({command.id, started ? "succeeded" : "failed",
                                            started ? "" : "updateCheckFailed", {}});
                trim_command_results();
                publish_status_snapshot();
                continue;
            }
            if (command.action == ControlAction::copy_logs ||
                command.action == ControlAction::save_logs) {
                ControlResult result{command.id};
                try {
                    if (!log_actions_ ||
                        !log_actions_->submit(command.action, command.id, saved_config_.language)) {
                        result.state = "failed";
                        result.error_code = "log_operation_busy";
                    }
                } catch (const std::exception& error) {
                    result.state = "failed";
                    result.error_code = "log_operation_failed";
                    result.detail = error.what();
                }
                command_results_.push_back(std::move(result));
                trim_command_results();
                continue;
            }
            const bool cancelling = command.action == ControlAction::cancel ||
                                    command.action == ControlAction::leave ||
                                    command.action == ControlAction::shutdown;
            if (!active_command_.empty() && !cancelling) {
                command_results_.push_back({command.id, "failed", "busy", {}});
                trim_command_results();
                continue;
            }
            if (cancelling)
                complete_command("cancelled");
            command_results_.push_back({command.id});
            active_command_ = command.id;
            trim_command_results();
            try {
                if (command.config && command.revision != config_revision_) {
                    complete_command("settings_conflict");
                    continue;
                }
                const auto old_role = role_;
                const auto lobby_id = lobby_manager_ ? lobby_manager_->lobby_id() : 0U;
                const bool connected = lobby_id != 0U;
                if ((command.action == ControlAction::host ||
                     command.action == ControlAction::join ||
                     command.action == ControlAction::client) &&
                    connected && !command.confirmed) {
                    complete_command("confirmation_required");
                    continue;
                }
                if (command.action == ControlAction::apply) {
                    const auto next = *command.config;
                    const bool interrupts =
                        connected &&
                        settings_interrupt_session(saved_config_, next, role_ == Command::host);
                    if (interrupts && !command.confirmed) {
                        complete_command("confirmation_required");
                        continue;
                    }
                    persist_settings(next);
                    if (interrupts) {
                        stop_session();
                        config_ = next;
                        role_ = old_role;
                        if (role_ == Command::host)
                            start_host();
                        else
                            request_client_join(lobby_id);
                    } else {
                        // Keep active protocol and CLI overrides until the corresponding setting is
                        // edited.
                        config_.log_level = next.log_level;
                        config_.language = next.language;
                        config_.tcp_latency_diagnostics = next.tcp_latency_diagnostics;
                        if (!connected)
                            config_ = next;
                        complete_command();
                    }
                } else if (command.action == ControlAction::client) {
                    if (lobby_manager_ && lobby_manager_->busy()) {
                        complete_command("busy");
                        continue;
                    }
                    if (command.config)
                        persist_settings(*command.config);
                    stop_session();
                    role_ = Command::client;
                    phase_ = "client";
                    complete_command();
                } else if (command.action == ControlAction::host ||
                           command.action == ControlAction::join) {
                    initialize_steam();
                    if (lobby_manager_->busy()) {
                        complete_command("busy");
                        continue;
                    }
                    if (command.config)
                        persist_settings(*command.config);
                    stop_session();
                    last_error_code_.clear();
                    last_error_detail_.clear();
                    pending_invite_ = 0;
                    if (command.action == ControlAction::host) {
                        role_ = Command::host;
                        start_host();
                    } else {
                        role_ = Command::client;
                        request_client_join(command.lobby_id);
                    }
                } else if (cancelling) {
                    stop_session();
                    pending_invite_ = 0;
                    last_error_code_.clear();
                    last_error_detail_.clear();
                    if (command.action == ControlAction::shutdown) {
                        shutdown_deadline_ =
                            std::chrono::steady_clock::now() + std::chrono::milliseconds{250};
                        phase_ = "stopping";
                    }
                    complete_command();
                } else if (command.action == ControlAction::retry_steam) {
                    initialize_steam();
                    complete_command();
                } else if (command.action == ControlAction::relays) {
                    initialize_steam();
                    steam_transport_->prepare_relay_pop_discovery();
                    complete_command();
                } else if (command.action == ControlAction::decline_invite) {
                    pending_invite_ = 0;
                    complete_command();
                } else if (command.action == ControlAction::load_friends ||
                           command.action == ControlAction::invite_friend) {
                    try {
                        complete_command(handle_friends_command(command));
                    } catch (const std::exception& error) {
                        spdlog::warn("Steam friends command failed: {}", error.what());
                        complete_command(command.action == ControlAction::load_friends
                                             ? "friends_unavailable" : "friend_invite_failed");
                    }
                } else if (command.action == ControlAction::kick) {
                    if (role_ != Command::host || !lobby_manager_ ||
                        !lobby_manager_->is_member(command.lobby_id) ||
                        command.lobby_id == steam_runtime_->current_user_id())
                        complete_command("host_only");
                    else {
                        static_cast<void>(enqueue_kick_request(command.lobby_id));
                        complete_command();
                    }
                }
            } catch (const std::exception& error) {
                complete_command("operation_failed", error.what());
                last_error_code_ = steam_runtime_ ? "operation_failed" : "steam_unavailable";
                last_error_detail_ = error.what();
                if (phase_ == "creating" || phase_ == "joining")
                    session_reset_pending_ = true;
            }
            publish_status_snapshot();
        }
        const auto now = std::chrono::steady_clock::now();
        while (command_results_.size() > 64U) {
            const auto old = std::ranges::find_if(
                command_results_, [this](const auto& r) { return r.id != active_command_; });
            command_results_.erase(old);
        }
        for (auto it = old_http_servers_.begin(); it != old_http_servers_.end();) {
            if (now >= it->second) {
                it->first->stop();
                it = old_http_servers_.erase(it);
            } else
                ++it;
        }
        if (shutdown_deadline_ && now >= *shutdown_deadline_)
            stop_requested_ = true;
    }

    std::string handle_friends_command(const ControlCommand& command) {
        if (role_ != Command::host)
            return "host_only";
        if (!steam_runtime_ || !steam_runtime_->logged_on())
            return "steam_unavailable";
        if (phase_ != "lobby" || !lobby_manager_ || lobby_manager_->lobby_id() != command.lobby_id ||
            lobby_manager_->owner_id() != steam_runtime_->current_user_id())
            return "friends_lobby_changed";

        invitations_.begin_lobby(command.lobby_id);
        if (command.action == ControlAction::load_friends) {
            std::vector<SteamFriend> friends;
            try {
                friends = steam_runtime_->friends();
            } catch (const SteamRuntimeError&) {
                return "friends_unavailable";
            }
            std::ranges::sort(friends, {}, &SteamFriend::steam_id);
            const bool same_lobby = friend_list_.lobby_id == command.lobby_id;
            for (auto& entry : friends) {
                entry.invite_again_at = invitations_.invite_again_at(entry.steam_id);
                if (same_lobby) {
                    const auto old = std::ranges::lower_bound(friend_list_.friends, entry.steam_id,
                                                               {}, &SteamFriend::steam_id);
                    if (old != friend_list_.friends.end() && old->steam_id == entry.steam_id)
                        entry.avatar = old->avatar;
                }
            }
            friend_list_ = {command.lobby_id, std::move(friends)};
            next_friend_avatar_ = 0;
            friend_avatar_passes_ = 3;
            next_friend_avatar_batch_ = {};
            friend_avatars_dirty_ = false;
            publish_friends();
            return {};
        }

        const auto id = command.friend_id;
        const auto error = invitations_.send(command.lobby_id, id, steam_runtime_->is_friend(id),
                                             lobby_manager_->is_member(id), kicked_members_.contains(id),
                                             InviteClock::now(), [this, id] {
                                                 return lobby_manager_->invite_friend(id);
                                             });
        if (error.empty()) {
            const auto entry = std::ranges::lower_bound(friend_list_.friends, id, {},
                                                        &SteamFriend::steam_id);
            if (entry != friend_list_.friends.end() && entry->steam_id == id) {
                entry->invite_again_at = invitations_.invite_again_at(id);
                publish_friends();
            }
        }
        return std::string{error};
    }

    void publish_friends() {
        published_friends_.store(std::make_shared<const FriendListSnapshot>(friend_list_));
        next_friend_avatar_publication_ = InviteClock::now() + std::chrono::milliseconds{200};
        friend_avatars_dirty_ = false;
    }

    void load_friend_avatars() {
        if (friend_list_.lobby_id == 0 || friend_avatar_passes_ == 0)
            return;
        const auto now = InviteClock::now();
        if (now < next_friend_avatar_batch_)
            return;
        constexpr std::size_t batch_size = 8;
        const auto end = std::min(next_friend_avatar_ + batch_size, friend_list_.friends.size());
        for (; next_friend_avatar_ < end; ++next_friend_avatar_) {
            auto& entry = friend_list_.friends[next_friend_avatar_];
            if (!entry.avatar) {
                entry.avatar = steam_runtime_->friend_avatar(entry.steam_id);
                friend_avatars_dirty_ = friend_avatars_dirty_ || static_cast<bool>(entry.avatar);
            }
        }
        if (end == friend_list_.friends.size()) {
            --friend_avatar_passes_;
            next_friend_avatar_ = 0;
            next_friend_avatar_batch_ = now + std::chrono::milliseconds{500};
        }
        if (friend_avatars_dirty_ && (now >= next_friend_avatar_publication_ || friend_avatar_passes_ == 0))
            publish_friends();
    }

    std::string cached_nickname(const std::uint64_t steam_id) {
        const auto now = std::chrono::steady_clock::now();
        CachedNickname& entry = nickname_cache_[steam_id];
        if (entry.value.empty() || now >= entry.refresh_after) {
            entry.value = steam_runtime_->persona_name(steam_id);
            entry.refresh_after = now + (entry.value == "unknown" ? std::chrono::seconds{10}
                                                                  : std::chrono::minutes{5});
        }
        return entry.value;
    }

    [[nodiscard]] std::uint64_t expected_lobby_owner_id() const noexcept {
        if (!steam_runtime_) {
            return 0U;
        }
        return role_ == Command::host ? steam_runtime_->current_user_id() : client_host_id_;
    }

    [[nodiscard]] LobbyHealth inspect_lobby_health() const {
        LobbyHealth health;
        health.lobby_id = lobby_manager_->lobby_id();
        health.expected_owner_id = expected_lobby_owner_id();
        if (health.lobby_id != 0U) {
            health.actual_owner_id = lobby_manager_->owner_id();
            health.members = lobby_manager_->members();
        }
        health.status = evaluate_lobby_ownership(health.lobby_id, steam_runtime_->current_user_id(),
                                                 health.expected_owner_id, health.actual_owner_id,
                                                 health.members);
        return health;
    }

    [[nodiscard]] static std::string lobby_health_failure(const std::string_view context,
                                                          const LobbyHealth& health) {
        return std::string{context} + " for Steam Lobby " + std::to_string(health.lobby_id) + ": " +
               std::string{lobby_ownership_status_name(health.status)} + ", expected owner " +
               std::to_string(health.expected_owner_id) + ", actual owner " +
               std::to_string(health.actual_owner_id);
    }

    [[nodiscard]] bool ensure_client_lobby_valid(const std::string_view context) {
        if (stop_requested_) {
            return false;
        }
        const LobbyHealth health = inspect_lobby_health();
        if (health.lobby_id != client_lobby_id_ || health.status != LobbyOwnershipStatus::valid) {
            fail(lobby_health_failure(context, health));
            return false;
        }
        return true;
    }

    void poll_lobby_health() {
        const auto now = std::chrono::steady_clock::now();
        if (stop_requested_ || now < next_lobby_health_check_) {
            return;
        }
        next_lobby_health_check_ = now + lobby_health_interval;
        if (join_in_progress_ || lobby_manager_->lobby_id() == 0U ||
            expected_lobby_owner_id() == 0U) {
            return;
        }

        const LobbyHealth health = inspect_lobby_health();
        if (health.status != LobbyOwnershipStatus::valid) {
            fail(lobby_health_failure("Steam Lobby ownership check failed", health));
        }
    }

    static PlayerConnectionState browser_state(const SessionState state) noexcept {
        switch (state) {
        case SessionState::waiting:
            return PlayerConnectionState::connected;
        case SessionState::handshaking:
            return PlayerConnectionState::connecting;
        case SessionState::active:
            return PlayerConnectionState::active;
        case SessionState::stopped:
            return PlayerConnectionState::disconnected;
        }
        return PlayerConnectionState::disconnected;
    }

    std::string current_session_status(const std::uint64_t lobby_id) const {
        if (join_in_progress_) {
            return "joining";
        }
        if (lobby_id == 0U) {
            return role_ == Command::host ? "creating_lobby" : "waiting_for_lobby";
        }
        if (std::ranges::any_of(sessions_, [](const auto& item) {
                return item.second->state() == SessionState::active;
            })) {
            return "active";
        }
        if (!sessions_.empty()) {
            return "connected";
        }
        if (role_ == Command::client && client_host_id_ != 0U) {
            return "connecting";
        }
        return "waiting";
    }

    void publish_status_snapshot() {
        if (!config_.web_ui_enabled && !gui_mode_)
            return;
        if (!steam_runtime_ || !lobby_manager_ || !steam_transport_) {
            StatusSnapshot snapshot;
            snapshot.application_version = application_version;
            snapshot.mode = "idle";
            snapshot.phase = phase_;
            snapshot.error_code = last_error_code_;
            snapshot.error_detail = last_error_detail_;
            fill_control_snapshot(snapshot);
            status_snapshot_.store(std::make_shared<const StatusSnapshot>(std::move(snapshot)));
            next_status_snapshot_ = std::chrono::steady_clock::now() + status_snapshot_interval;
            return;
        }

        const std::uint64_t local_steam_id = steam_runtime_->current_user_id();
        const std::uint64_t lobby_id = lobby_manager_->lobby_id();
        const std::uint64_t owner_id = lobby_manager_->owner_id();
        const std::vector<std::uint64_t> actual_members = lobby_manager_->members();
        const auto is_actual_member = [&actual_members](const std::uint64_t steam_id) {
            return std::ranges::find(actual_members, steam_id) != actual_members.end();
        };
        std::vector<std::uint64_t> displayed_members = actual_members;
        if (!is_actual_member(local_steam_id)) {
            displayed_members.push_back(local_steam_id);
        }

        StatusSnapshot snapshot{
            .application_version = std::string{application_version},
            .mode = role_ == Command::host     ? "host"
                    : role_ == Command::client ? "client"
                                               : "idle",
            .tunnel_type = std::string{connection_type_name(config_.connection_type)},
            .lobby_id = lobby_id,
            .session_status = current_session_status(lobby_id),
            .local_steam_id = local_steam_id,
            .local_nickname = cached_nickname(local_steam_id),
        };
        snapshot.phase = phase_;
        snapshot.error_code = last_error_code_;
        snapshot.error_detail = last_error_detail_;
        snapshot.local_port = client_listeners_ ? client_listeners_->port() : 0U;
        snapshot.busy = join_in_progress_ || lobby_manager_->busy();
        fill_control_snapshot(snapshot);
        snapshot.players.reserve(displayed_members.size());

        for (const std::uint64_t steam_id : displayed_members) {
            const bool lobby_member = is_actual_member(steam_id);
            PlayerStatus player{
                .steam_id = steam_id,
                .nickname = cached_nickname(steam_id),
                .lobby_member = lobby_member,
                .host = owner_id != 0U && steam_id == owner_id,
                .connection_state = steam_id == local_steam_id
                                        ? (lobby_member ? PlayerConnectionState::connected
                                                        : PlayerConnectionState::disconnected)
                                        : PlayerConnectionState::lobby_only,
                .tcp_state = supports_tcp(config_.connection_type) ? "idle" : "disabled",
                .udp_state = supports_udp(config_.connection_type) ? "idle" : "disabled",
            };

            HSteamNetConnection connection = k_HSteamNetConnection_Invalid;
            const auto session =
                std::find_if(sessions_.begin(), sessions_.end(), [steam_id](const auto& item) {
                    return item.second->remote_steam_id() == steam_id;
                });
            if (session != sessions_.end()) {
                connection = session->first;
                player.connection_state = browser_state(session->second->state());
                const TunnelSessionStatistics traffic = session->second->statistics();
                player.tcp_state = channel_state_name(session->second->tcp_state());
                player.udp_state = channel_state_name(session->second->udp_state());
                player.tcp_bytes_sent = traffic.tcp_to_steam_bytes;
                player.tcp_bytes_received = traffic.steam_to_tcp_bytes;
                player.udp_bytes_sent = traffic.udp_to_steam_bytes;
                player.udp_bytes_received = traffic.steam_to_udp_bytes;
                player.udp_datagrams_sent = traffic.udp_to_steam_datagrams;
                player.udp_datagrams_received = traffic.steam_to_udp_datagrams;
                player.udp_dropped_datagrams = traffic.udp_dropped_datagrams;
                player.bytes_sent = player.tcp_bytes_sent + player.udp_bytes_sent;
                player.bytes_received = player.tcp_bytes_received + player.udp_bytes_received;
            } else if (role_ == Command::client && steam_id == client_host_id_) {
                connection = client_connection_;
                if (connection != k_HSteamNetConnection_Invalid) {
                    player.connection_state = PlayerConnectionState::connecting;
                }
            }

            if (connection != k_HSteamNetConnection_Invalid) {
                const std::optional<ConnectionStatistics> statistics =
                    steam_transport_->connection_statistics(connection);
                if (statistics) {
                    player.ping_ms = statistics->ping_ms;
                    player.local_connection_quality = statistics->local_connection_quality;
                    player.remote_connection_quality = statistics->remote_connection_quality;
                    player.pending_reliable_bytes = statistics->pending_reliable_bytes;
                    player.pending_unreliable_bytes = statistics->pending_unreliable_bytes;
                    const auto queue_limit = effective_queue_limit(config_);
                    const auto udp_reserve =
                        statistics->dedicated_udp_lane ? udp_lane_queue_limit(queue_limit) : 0U;
                    player.send_queue_limit_bytes = queue_limit + udp_reserve;
                    player.outgoing_bytes_per_second = statistics->outgoing_bytes_per_second;
                    player.incoming_bytes_per_second = statistics->incoming_bytes_per_second;
                    if (!statistics->relay_pop.empty()) {
                        player.relay_pop = statistics->relay_pop;
                    }
                    if (session == sessions_.end() &&
                        statistics->state == k_ESteamNetworkingConnectionState_Connected) {
                        player.connection_state = PlayerConnectionState::connected;
                    }
                }
            }
            if (kicked_members_.contains(steam_id)) {
                player.connection_state = PlayerConnectionState::kicked;
            }
            snapshot.players.push_back(std::move(player));
        }

        std::ranges::sort(snapshot.players,
                          [](const PlayerStatus& left, const PlayerStatus& right) {
                              if (left.host != right.host) {
                                  return left.host;
                              }
                              if (left.nickname != right.nickname) {
                                  return left.nickname < right.nickname;
                              }
                              return left.steam_id < right.steam_id;
                          });
        status_snapshot_.store(std::make_shared<const StatusSnapshot>(std::move(snapshot)),
                               std::memory_order_release);
        next_status_snapshot_ = std::chrono::steady_clock::now() + status_snapshot_interval;
    }

    void poll_status_snapshot() {
        if ((config_.web_ui_enabled || gui_mode_) &&
            std::chrono::steady_clock::now() >= next_status_snapshot_) {
            publish_status_snapshot();
        }
    }

    bool configure_routing(const std::optional<RelayPopCandidate>& fallback = std::nullopt) {
        if (config_.relay_mode == "manual") {
            const auto pops = steam_transport_->ranked_relay_pops();
            if (std::ranges::none_of(
                    pops, [this](const auto& pop) { return pop.code == config_.relay_pop; })) {
                steam_transport_->prepare_relay_pop_discovery();
                fail("Selected Steam relay POP " + config_.relay_pop +
                         " is not reachable. Refresh relay measurements and retry or choose "
                         "another POP.",
                     "relay_unavailable");
                return false;
            }
            steam_transport_->force_relay_cluster(config_.relay_pop);
        } else {
            steam_transport_->force_relay_cluster(fallback ? fallback->code : "");
        }
        return true;
    }

    void start_host() {
        phase_ = "creating";
        steam_transport_->set_queue_limit(effective_queue_limit(config_));
        if (!configure_routing())
            return;
        session_nonce_ = generate_session_nonce();
        const LobbyMetadata metadata{
            .project_id = config_.expected_project_id,
            .protocol_version = std::to_string(TunnelProtocol::version),
            .application_version = std::string{application_version},
            .tunnel_type = std::string{connection_type_name(config_.connection_type)},
            .host_steam_id = steam_runtime_->current_user_id(),
            .session_status = "waiting",
            .session_nonce = encode_session_nonce(session_nonce_),
            .max_clients = config_.max_clients,
            .steam_virtual_port = config_.steam_virtual_port,
        };

        steam_transport_->set_authorization_handler([this](const std::uint64_t remote_id) {
            const LobbyHealth health = inspect_lobby_health();
            const bool remote_is_member =
                std::ranges::find(health.members, remote_id) != health.members.end();
            const bool authorized = health.status == LobbyOwnershipStatus::valid &&
                                    remote_id != steam_runtime_->current_user_id() &&
                                    remote_is_member && !kicked_members_.contains(remote_id) &&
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
                  << "Target endpoint (" << connection_type_name(config_.connection_type)
                  << "): " << config_.target_host << ':' << config_.target_port << '\n';

        lobby_manager_->create_lobby(
            metadata,
            [this](const std::uint64_t lobby_id, std::string error) {
                if (!error.empty()) {
                    fail(std::move(error));
                    return;
                }
                try {
                    steam_transport_->start_listener(config_.steam_virtual_port,
                                                     config_.connection_type);
                    std::cout << "Lobby created: " << lobby_id << '\n'
                              << "Waiting for clients...\n";
                    spdlog::info("Lobby {} created for up to {} clients", lobby_id,
                                 config_.max_clients);
                    phase_ = "lobby";
                    complete_command();
                    publish_status_snapshot();
                    schedule_status_page_open();
                    SteamFriends()->SetRichPresence(
                        "connect", ("+connect_lobby " + std::to_string(lobby_id)).c_str());
                    if (!gui_mode_ && !lobby_manager_->invite_friends()) {
                        spdlog::warn("Steam Overlay invitation dialog was not opened");
                    }
                } catch (const std::exception& exception) {
                    fail(exception.what());
                }
            },
            config_.lobby_type);
    }

    void start_client() {
        phase_ = "client";
        std::cout << "Steam P2P Tunnel " << application_version << '\n'
                  << "Mode: Client\n"
                  << "Steam AppID: " << config_.steam_app_id << " (Spacewar)\n"
                  << "Waiting for a Steam invitation or Lobby ID...\n";
        if (options_.lobby_id) {
            request_client_join(*options_.lobby_id);
        } else if (!gui_mode_) {
            prompt_for_lobby_id();
        }
    }

    void request_client_join(const std::uint64_t lobby_id) {
        if (lobby_id == 0U || join_in_progress_ || lobby_manager_->lobby_id() != 0U) {
            return;
        }
        join_in_progress_ = true;
        phase_ = "joining";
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
                        .tunnel_type = {},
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

                    config_.connection_type = actual.tunnel_type == "tcp"   ? ConnectionType::tcp
                                              : actual.tunnel_type == "udp" ? ConnectionType::udp
                                                                            : ConnectionType::both;
                    config_.steam_virtual_port = actual.steam_virtual_port;
                    session_nonce_ = decode_session_nonce(actual.session_nonce);
                    client_host_id_ = actual.host_steam_id;
                    client_lobby_id_ = joined_lobby;
                    spdlog::info("Lobby {} metadata validated; Host Steam user {}", joined_lobby,
                                 steam_runtime_->user_label(client_host_id_));
                    phase_ = "lobby";
                    publish_status_snapshot();
                    schedule_status_page_open();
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
        if (!ensure_client_lobby_valid("Cannot start a Client P2P connection")) {
            return;
        }
        steam_transport_->set_queue_limit(effective_queue_limit(config_));
        if (!configure_routing(forced_pop))
            return;
        client_connection_ = steam_transport_->connect(client_host_id_, config_.steam_virtual_port,
                                                        config_.connection_type);
        next_reconnect_.reset();
        spdlog::info("Started P2P connection {} to Host {} using {} routing{}", client_connection_,
                     steam_runtime_->user_label(client_host_id_),
                     config_.relay_mode == "manual" ? "manual POP " + config_.relay_pop
                     : forced_pop                   ? "forced POP"
                                                    : "automatic Steam",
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
            if (role_ == Command::host) {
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
            .connection_type = config_.connection_type,
            .session_nonce = session_nonce_,
            .target_host = config_.target_host,
            .target_port = config_.target_port,
            .handshake_timeout = std::chrono::seconds{config_.handshake_timeout_seconds},
            .idle_timeout = std::chrono::seconds{config_.idle_timeout_seconds},
            .queue_limit_bytes = effective_queue_limit(config_),
        };
    }

    std::shared_ptr<TunnelSession> make_session(const SessionRole role,
                                                const HSteamNetConnection connection,
                                                const std::uint64_t remote_steam_id) {
        const std::string remote_label = steam_runtime_->user_label(remote_steam_id);
        auto session = std::make_shared<TunnelSession>(
            io_context_, make_session_options(role, remote_steam_id),
            [this, connection](const std::span<const std::byte> wire, const DeliveryMode mode) {
                return steam_transport_->send(connection, wire, mode);
            },
            [this, connection](const DeliveryMode mode) {
                return steam_transport_->send_queue_status(connection, mode);
            },
            [this, connection](const int reason, std::string message) {
                std::scoped_lock lock{pending_close_mutex_};
                pending_transport_closes_.push_back(PendingTransportClose{
                    .connection = connection,
                    .reason = reason,
                    .message = std::move(message),
                });
            },
            [event_logger = SessionEventLogger{remote_label}](
                const SessionState state, const SessionEventKind event_kind,
                const std::string_view reason) mutable {
                event_logger.log(state, event_kind, reason);
            },
            role == SessionRole::client ? TunnelSession::ReadyHandler{[this, connection] {
                std::scoped_lock lock{pending_ready_mutex_};
                pending_client_ready_.push_back(connection);
            }}
                                        : TunnelSession::ReadyHandler{},
            role == SessionRole::client
                ? TunnelSession::UdpDeliveryHandler{[this](
                                                        const std::span<const std::byte> datagram,
                                                        UdpForwarder::WriteTimingHandler timing) {
                      const auto listeners = client_delivery_.load();
                      return listeners ? listeners->try_send_udp(datagram, std::move(timing))
                                       : std::optional{UdpDropReason::local_unavailable};
                  }}
                : TunnelSession::UdpDeliveryHandler{});
        session->set_latency_diagnostics(saved_config_.tcp_latency_diagnostics);
        return session;
    }

    void create_host_session(const HSteamNetConnection connection,
                             const std::uint64_t remote_steam_id) {
        if (sessions_.contains(connection)) {
            return;
        }
        if (!lobby_manager_->is_member(remote_steam_id) ||
            kicked_members_.contains(remote_steam_id) || sessions_.size() >= config_.max_clients) {
            steam_transport_->close_connection(connection, k_ESteamNetConnectionEnd_App_Generic,
                                               "Client is no longer authorized or Host is full");
            return;
        }
        const std::shared_ptr<TunnelSession> session =
            make_session(SessionRole::host, connection, remote_steam_id);
        if (!activate_session(connection, session))
            return;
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
        static_cast<void>(activate_session(connection, session));
    }

    bool activate_session(const HSteamNetConnection connection,
                          const std::shared_ptr<TunnelSession>& session) {
        if (config_.connection_type == ConnectionType::both) {
            const auto result = steam_transport_->enable_udp_send_lane(connection);
            if (result != k_EResultOK) {
                spdlog::warn("Steam rejected the separate UDP lane for connection {} (EResult {}). "
                             "Using the shared send queue",
                             connection, static_cast<int>(result));
            }
        }
        session->start();
        {
            std::scoped_lock lock{receive_sessions_mutex_};
            sessions_.emplace(connection, session);
        }
        // Steam retains early messages on the connection until its session can receive them.
        if (!steam_transport_->enable_receive(connection)) {
            constexpr char reason[] = "Failed to assign the P2P connection to its poll group";
            steam_transport_->close_connection(
                connection, k_ESteamNetConnectionEnd_AppException_Generic, reason);
            disconnect_session(connection, reason, true);
            return false;
        }
        start_receive_thread();
        return true;
    }

    void start_client_listeners(const HSteamNetConnection connection) {
        const auto iterator = sessions_.find(connection);
        if (iterator == sessions_.end() || client_listeners_) {
            return;
        }
        const std::shared_ptr<TunnelSession> session = iterator->second;
        const std::weak_ptr<TunnelSession> weak_session = session;
        client_listeners_ = std::make_shared<ClientListeners>(io_context_);
        const std::uint16_t selected_port = client_listeners_->start(
            ClientListenerOptions{
                .connection_type = config_.connection_type,
                .bind_host = config_.client_bind_host,
                .range_start = config_.client_port,
                .range_end = client_port_search_end(config_.client_port),
                .port_override = options_.local_port,
                .udp_endpoint_idle_timeout = std::chrono::seconds{config_.idle_timeout_seconds},
            },
            [weak_session](asio::ip::tcp::socket socket) mutable {
                const std::shared_ptr<TunnelSession> active_session = weak_session.lock();
                if (!active_session ||
                    !active_session->try_attach_client_socket(std::move(socket))) {
                    spdlog::warn("Rejected an additional local TCP connection");
                }
            },
            [weak_session](const std::span<const std::byte> datagram) {
                if (const std::shared_ptr<TunnelSession> active = weak_session.lock()) {
                    active->receive_local_udp_datagram(datagram);
                }
            },
            [](const std::string& reason) { spdlog::error("{}", reason); },
            [weak_session](const UdpDropReason reason) {
                if (const std::shared_ptr<TunnelSession> active = weak_session.lock()) {
                    active->record_udp_drop(reason);
                }
            });

        client_delivery_.store(client_listeners_);
        complete_command();
        client_reconnect_attempt_ = 0U;
        pop_fallback_active_ = false;
        pop_discovery_deadline_.reset();
        next_pop_attempt_.reset();
        pop_candidates_.clear();
        pop_candidate_index_ = 0U;
        std::cout << "Connected to lobby: " << client_lobby_id_ << '\n'
                  << "Connected to host: " << steam_runtime_->user_label(client_host_id_) << '\n'
                  << "Local port selected: " << selected_port << '\n';
        if (supports_tcp(config_.connection_type)) {
            std::cout << "Local TCP server address: " << config_.client_bind_host << ':'
                      << selected_port << '\n';
        }
        if (supports_udp(config_.connection_type)) {
            std::cout << "Local UDP endpoint: " << config_.client_bind_host << ':' << selected_port
                      << '\n';
        }
        std::cout << "Tunnel is ready. Keep this terminal open.\n";
        spdlog::info("Client {} listener selected {}:{}",
                     connection_type_name(config_.connection_type), config_.client_bind_host,
                     selected_port);
    }

    void disconnect_session(const HSteamNetConnection connection, const std::string& reason,
                            const bool allow_client_reconnect) {
        decltype(sessions_)::node_type entry;
        {
            std::scoped_lock lock{receive_sessions_mutex_};
            entry = sessions_.extract(connection);
        }
        if (sessions_.empty())
            stop_receive_thread();
        if (!entry.empty()) {
            const auto& session = entry.mapped();
            if (saved_config_.tcp_latency_diagnostics)
                log_session_latency(connection, *session);
            const TunnelSessionStatistics stats = session->statistics();
            spdlog::info("Session {} closed: {}; TCP {}/{}, UDP {}/{} bytes, UDP drops {}",
                         steam_runtime_->user_label(session->remote_steam_id()), reason,
                         stats.tcp_to_steam_bytes, stats.steam_to_tcp_bytes,
                         stats.udp_to_steam_bytes, stats.steam_to_udp_bytes,
                         stats.udp_dropped_datagrams);
            session->transport_disconnected(reason);
        }

        if (role_ == Command::client && connection == client_connection_) {
            client_connection_ = k_HSteamNetConnection_Invalid;
            if (client_listeners_) {
                client_delivery_.store({});
                client_listeners_->stop();
                client_listeners_.reset();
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

    void close_session_for_member(const std::uint64_t remote_id,
                                  const std::string& reason = "Steam user left the active Lobby") {
        const bool owner_left = role_ == Command::client && remote_id == client_host_id_;
        for (auto iterator = sessions_.begin(); iterator != sessions_.end(); ++iterator) {
            if (iterator->second->remote_steam_id() == remote_id) {
                const HSteamNetConnection connection = iterator->first;
                steam_transport_->close_connection(connection, k_ESteamNetConnectionEnd_App_Generic,
                                                   reason);
                disconnect_session(connection, reason, false);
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

    bool enqueue_kick_request(const std::uint64_t steam_id) {
        constexpr std::size_t maximum_pending_requests = 32U;
        if (steam_id == 0U || stop_requested_) {
            return false;
        }
        std::scoped_lock lock{pending_kick_mutex_};
        if (std::ranges::find(pending_kicks_, steam_id) != pending_kicks_.end()) {
            return true;
        }
        if (pending_kicks_.size() >= maximum_pending_requests) {
            return false;
        }
        pending_kicks_.push_back(steam_id);
        return true;
    }

    void drain_kick_requests() {
        std::vector<std::uint64_t> pending;
        {
            std::scoped_lock lock{pending_kick_mutex_};
            pending.swap(pending_kicks_);
        }
        for (const std::uint64_t steam_id : pending) {
            const std::uint64_t owner_id = lobby_manager_->owner_id();
            const std::uint64_t local_id = steam_runtime_->current_user_id();
            if (role_ != Command::host || owner_id != local_id || steam_id == owner_id ||
                !lobby_manager_->is_member(steam_id) || kicked_members_.contains(steam_id)) {
                spdlog::warn("Ignored stale or unauthorized kick request for SteamID {}", steam_id);
                continue;
            }

            kicked_members_.insert(steam_id);
            const bool notified = lobby_manager_->request_member_leave(steam_id);
            close_session_for_member(steam_id, "Removed from the tunnel by the Lobby owner");
            publish_status_snapshot();
            spdlog::warn("Host removed Steam user {} from the tunnel{}",
                         steam_runtime_->user_label(steam_id),
                         notified ? " and requested Lobby departure"
                                  : "; Lobby departure request could not be sent");
        }
    }

    void schedule_client_reconnect() {
        if (!ensure_client_lobby_valid("Cannot schedule a Client P2P reconnect")) {
            return;
        }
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
        if (config_.relay_mode == "manual") {
            fail("Selected Steam relay is unavailable; select another POP or Auto");
            return;
        }
        if (!ensure_client_lobby_valid("Cannot start Client relay fallback")) {
            return;
        }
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
        if (stop_requested_) {
            return;
        }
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
        if (!ensure_client_lobby_valid("Cannot start a forced POP connection")) {
            return;
        }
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
        if (stop_requested_) {
            return;
        }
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
        if (stop_requested_) {
            return;
        }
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
        if (stop_requested_ || !next_reconnect_ ||
            std::chrono::steady_clock::now() < *next_reconnect_) {
            return;
        }
        next_reconnect_.reset();
        if (!ensure_client_lobby_valid("Cannot continue a Client P2P reconnect")) {
            return;
        }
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

    void drain_client_ready_requests() {
        std::vector<HSteamNetConnection> pending;
        {
            std::scoped_lock lock{pending_ready_mutex_};
            pending.swap(pending_client_ready_);
        }
        for (const HSteamNetConnection connection : pending) {
            try {
                start_client_listeners(connection);
            } catch (const std::exception& exception) {
                fail(exception.what());
            }
        }
    }

    void set_latency_diagnostics(const bool enabled) {
        if (!enabled)
            for (const auto& [connection, session] : sessions_)
                log_session_latency(connection, *session);
        {
            std::scoped_lock lock{receive_diagnostics_mutex_, receive_sessions_mutex_};
            ++receive_diagnostics_epoch_;
            receive_diagnostics_ = {};
            for (const auto& [connection, session] : sessions_) {
                static_cast<void>(connection);
                session->set_latency_diagnostics(enabled);
            }
        }
        steam_latency_samples_.clear();
        main_stage_samples_ = {};
        main_sleep_samples_ = {};
        next_diagnostics_sample_ = {};
        next_diagnostics_log_ = std::chrono::steady_clock::now() + diagnostics_log_interval;
        diagnostics_logger_->info("Network latency diagnostics {} schema=5 unix_ms={}",
                                  enabled ? "enabled" : "disabled", current_unix_ms());
        diagnostics_logger_->flush();
    }

    void log_session_latency(const HSteamNetConnection connection, TunnelSession& session) {
        auto steam = steam_latency_samples_.extract(connection);
        const auto stats = steam.empty() ? SteamLatencySamples{} : std::move(steam.mapped());
        const auto steady_report_time = DiagnosticClock::now();
        const auto reported_at = current_unix_ms();
        const auto udp = session.take_udp_latency_samples();
        const bool udp_activity =
            udp.tx_datagrams != 0 || udp.rx_datagrams != 0 || udp.socket_write.count != 0 ||
            std::ranges::any_of(udp.drops, [](const auto count) { return count != 0; });
        if (udp_activity)
            log_udp_latency(connection, session, stats, udp, steady_report_time, reported_at);
        const auto tcp = session.take_tcp_latency_samples();
        if ((steam.empty() || session.tcp_state() != ChannelState::active) &&
            tcp.batch_wait.count == 0 && tcp.poll_to_dispatch.count == 0 &&
            tcp.read_pause_age.count == 0 && tcp.read_retry_late.count == 0 &&
            tcp.batch_timer_late.count == 0 && tcp.tcp_write.count == 0)
            return;

        const auto role = role_ == Command::host ? "host" : "client";
        const auto rtt = stats.rtt_ms ? std::to_string(*stats.rtt_ms) : "n/a";
        diagnostics_logger_->info(
            "TCP latency role={} peer={} connection={} relay={} steam_rtt_ms={} "
            "steam_send_queue_peak_ms={} queue_samples={} steam_pending_peak_B={} "
            "steam_unacked_peak_B={} steam_send_rate_Bps={} "
            "tcp_batch_peak_ms={} tcp_frames_out={} steam_receive_wait_peak_ms={} "
            "poll_to_tcp_write_peak_ms={} tcp_write_peak_ms={} steam_to_tcp_peak_ms={} "
            "tcp_frames_in={} steam_receive_samples={} unix_ms={} lobby={} "
            "route={} remote_pop={} rtt_peak_ms={} steam_send_rate_min_Bps={} "
            "steam_send_rate_max_Bps={} steam_in_peak_Bps={:.0f} steam_out_peak_Bps={:.0f} "
            "steam_local_quality_min_pct={} steam_remote_quality_min_pct={} "
            "steam_send_queue_avg_ms={} steam_receive_wait_avg_ms={} tcp_tx_B={} tcp_rx_B={}",
            role, session.remote_steam_id(), connection, pop_label(stats.relay), rtt,
            latency_ms(stats.send_queue), stats.send_queue.count, stats.pending_bytes_peak,
            stats.unacked_bytes_peak, stats.send_rate_bytes_per_second, latency_ms(tcp.batch_wait),
            tcp.batch_wait.count, latency_ms(tcp.steam_receive_wait),
            latency_ms(tcp.poll_to_tcp_write), latency_ms(tcp.tcp_write),
            latency_ms(tcp.steam_to_tcp), tcp.tcp_write.count, tcp.steam_receive_wait.count,
            reported_at, lobby_manager_ ? lobby_manager_->lobby_id() : 0U, stats.route,
            pop_label(stats.remote_pop), latency_ms(stats.rtt), stats.send_rate_min,
            stats.send_rate_max, stats.incoming_rate_peak, stats.outgoing_rate_peak,
            quality_percent(stats.local_quality_min), quality_percent(stats.remote_quality_min),
            average_latency_ms(stats.send_queue), average_latency_ms(tcp.steam_receive_wait),
            tcp.bytes_sent, tcp.bytes_written);
        const auto poll = tcp.receive_peak_poll.value_or(ReceivePollContext{});
        const auto peak_at =
            tcp.steam_receive_wait.count == 0
                ? "n/a"
                : std::to_string(reported_at -
                                 std::chrono::duration_cast<std::chrono::milliseconds>(
                                     steady_report_time - tcp.receive_peak_at)
                                     .count());
        diagnostics_logger_->info(
            "TCP forwarding role={} connection={} unix_ms={} "
            "poll_to_dispatch_peak_ms={} dispatch_to_write_queue_peak_ms={} "
            "tcp_write_queue_wait_peak_ms={} tcp_write_queue_peak_B={} "
            "tcp_write_queue_peak_frames={} "
            "steam_submit_peak_ms={} tcp_batch_timer_late_peak_ms={} "
            "tcp_read_pause_age_peak_ms={} tcp_read_pause_starts={} tcp_read_delay_checks={} "
            "tcp_read_byte_checks={} tcp_read_budget_checks={} tcp_read_retry_late_peak_ms={} "
            "steam_receive_over_20ms={} steam_receive_over_50ms={} steam_receive_over_100ms={} "
            "rx_peak_at_unix_ms={} rx_peak_poll_gap_ms={} rx_peak_poll_call_ms={} "
            "rx_peak_clock_sample_ms={} "
            "rx_peak_poll_messages={} "
            "rx_peak_prev_poll_messages={} rx_peak_between_polls_stage={} "
            "rx_peak_between_polls_stage_ms={}",
            role, connection, reported_at, latency_ms(tcp.poll_to_dispatch),
            latency_ms(tcp.dispatch_to_write_queue), latency_ms(tcp.tcp_write_queue_wait),
            tcp.write_queue_peak_bytes, tcp.write_queue_peak_frames, latency_ms(tcp.steam_submit),
            latency_ms(tcp.batch_timer_late), latency_ms(tcp.read_pause_age), tcp.read_pause_starts,
            tcp.read_delay_checks, tcp.read_byte_checks, tcp.read_budget_checks,
            latency_ms(tcp.read_retry_late), tcp.steam_receive_over_20ms,
            tcp.steam_receive_over_50ms, tcp.steam_receive_over_100ms, peak_at,
            poll.gap ? duration_ms(*poll.gap) : "n/a",
            tcp.receive_peak_poll ? duration_ms(poll.call) : "n/a",
            poll.clock_sample ? duration_ms(*poll.clock_sample) : "n/a",
            tcp.receive_peak_poll ? std::to_string(poll.messages) : "n/a",
            optional_number(poll.previous_messages), poll.longest_stage,
            tcp.receive_peak_poll ? duration_ms(poll.longest_stage_time) : "n/a");
    }

    void log_udp_latency(const HSteamNetConnection connection, const TunnelSession& session,
                         const SteamLatencySamples& steam, const UdpLatencySamples& udp,
                         const DiagnosticClock::time_point steady_report_time,
                         const std::int64_t reported_at) const {
        const auto role = role_ == Command::host ? "host" : "client";
        const auto poll = udp.receive_peak_poll.value_or(ReceivePollContext{});
        const auto peak_at =
            udp.steam_receive_wait.count == 0
                ? "n/a"
                : std::to_string(reported_at -
                                 std::chrono::duration_cast<std::chrono::milliseconds>(
                                     steady_report_time - udp.receive_peak_at)
                                     .count());
        const auto drop = [&udp](const UdpDropReason reason) {
            return udp.drops[static_cast<std::size_t>(reason)];
        };
        diagnostics_logger_->info(
            "UDP latency role={} peer={} connection={} unix_ms={} lobby={} relay={} remote_pop={} "
            "route={} steam_rtt_ms={} rtt_peak_ms={} steam_send_rate_Bps={} "
            "steam_local_quality_min_pct={} steam_remote_quality_min_pct={} "
            "steam_udp_queue={} steam_send_queue_peak_ms={} steam_pending_unreliable_peak_B={} "
            "udp_tx_datagrams={} udp_tx_B={} udp_rx_datagrams={} udp_rx_B={} socket_writes={} "
            "drop_not_ready={} drop_invalid_size={} drop_steam_queue_limit={} drop_steam_queue_delay={} "
            "drop_steam_rejected={} "
            "drop_local_unavailable={} drop_local_queue_full={} drop_local_socket_error={} "
            "drop_local_foreign_endpoint={}",
            role, session.remote_steam_id(), connection, reported_at,
            lobby_manager_ ? lobby_manager_->lobby_id() : 0U, pop_label(steam.relay),
            pop_label(steam.remote_pop), steam.route,
            steam.rtt_ms ? std::to_string(*steam.rtt_ms) : "n/a", latency_ms(steam.rtt),
            steam.send_rate_bytes_per_second, quality_percent(steam.local_quality_min),
            quality_percent(steam.remote_quality_min), steam.udp_queue_mode,
            latency_ms(steam.udp_send_queue),
            steam.pending_unreliable_bytes_peak, udp.tx_datagrams, udp.tx_bytes, udp.rx_datagrams,
            udp.rx_bytes, udp.socket_write.count, drop(UdpDropReason::not_ready),
            drop(UdpDropReason::invalid_size), drop(UdpDropReason::steam_queue_limit),
            drop(UdpDropReason::steam_queue_delay), drop(UdpDropReason::steam_rejected),
            drop(UdpDropReason::local_unavailable),
            drop(UdpDropReason::local_queue_full), drop(UdpDropReason::local_socket_error),
            drop(UdpDropReason::local_foreign_endpoint));
        diagnostics_logger_->info(
            "UDP forwarding role={} connection={} unix_ms={} local_to_steam_peak_ms={} "
            "steam_submit_peak_ms={} steam_receive_wait_avg_ms={} steam_receive_wait_peak_ms={} "
            "steam_receive_samples={} steam_receive_over_20ms={} steam_receive_over_50ms={} "
            "steam_receive_over_100ms={} poll_to_dispatch_peak_ms={} "
            "dispatch_to_forwarder_peak_ms={} "
            "write_queue_peak_ms={} write_queue_depth_peak={} socket_write_peak_ms={} "
            "steam_to_socket_peak_ms={} "
            "rx_peak_at_unix_ms={} rx_peak_poll_gap_ms={} rx_peak_poll_call_ms={} "
            "rx_peak_clock_sample_ms={} rx_peak_poll_messages={} rx_peak_prev_poll_messages={} "
            "rx_peak_between_polls_stage={} rx_peak_between_polls_stage_ms={}",
            role, connection, reported_at, latency_ms(udp.local_to_steam),
            latency_ms(udp.steam_submit), average_latency_ms(udp.steam_receive_wait),
            latency_ms(udp.steam_receive_wait), udp.steam_receive_wait.count,
            udp.steam_receive_over_20ms, udp.steam_receive_over_50ms, udp.steam_receive_over_100ms,
            latency_ms(udp.poll_to_dispatch), latency_ms(udp.dispatch_to_forwarder),
            latency_ms(udp.write_queue_wait), udp.write_queue_depth_peak,
            latency_ms(udp.socket_write), latency_ms(udp.steam_to_socket), peak_at,
            poll.gap ? duration_ms(*poll.gap) : "n/a",
            udp.receive_peak_poll ? duration_ms(poll.call) : "n/a",
            poll.clock_sample ? duration_ms(*poll.clock_sample) : "n/a",
            udp.receive_peak_poll ? std::to_string(poll.messages) : "n/a",
            optional_number(poll.previous_messages), poll.longest_stage,
            udp.receive_peak_poll ? duration_ms(poll.longest_stage_time) : "n/a");
    }

    void poll_latency_diagnostics() {
        if (sessions_.empty())
            return;
        const auto now = std::chrono::steady_clock::now();
        if (now < next_diagnostics_sample_)
            return;
        next_diagnostics_sample_ = now + diagnostics_sample_interval;
        for (const auto& [connection, session] : sessions_) {
            if (session->tcp_state() != ChannelState::active &&
                session->udp_state() != ChannelState::active)
                continue;
            const auto stats = steam_transport_->connection_statistics(connection);
            if (!stats)
                continue;
            auto& samples = steam_latency_samples_[connection];
            samples.rtt_ms = stats->ping_ms;
            if (stats->ping_ms)
                samples.rtt.add(std::chrono::milliseconds{*stats->ping_ms});
            if (stats->send_queue_time)
                samples.send_queue.add(*stats->send_queue_time);
            if (stats->udp_send_queue_time)
                samples.udp_send_queue.add(*stats->udp_send_queue_time);
            samples.udp_queue_mode = stats->dedicated_udp_lane ? "dedicated" : "shared";
            samples.pending_bytes_peak = std::max(
                samples.pending_bytes_peak,
                stats->pending_reliable_bytes + stats->pending_unreliable_bytes);
            samples.pending_unreliable_bytes_peak =
                std::max(samples.pending_unreliable_bytes_peak, stats->pending_unreliable_bytes);
            samples.unacked_bytes_peak = std::max(samples.unacked_bytes_peak,
                                                  stats->sent_unacknowledged_reliable_bytes);
            samples.send_rate_bytes_per_second = stats->send_rate_bytes_per_second;
            if (const auto rate = stats->send_rate_bytes_per_second; rate > 0) {
                samples.send_rate_min =
                    samples.send_rate_min == 0 ? rate : std::min(samples.send_rate_min, rate);
                samples.send_rate_max = std::max(samples.send_rate_max, rate);
            }
            samples.incoming_rate_peak =
                std::max(samples.incoming_rate_peak, stats->incoming_bytes_per_second);
            samples.outgoing_rate_peak =
                std::max(samples.outgoing_rate_peak, stats->outgoing_bytes_per_second);
            if (const auto quality = stats->local_connection_quality)
                samples.local_quality_min =
                    std::min(samples.local_quality_min.value_or(*quality), *quality);
            if (const auto quality = stats->remote_connection_quality)
                samples.remote_quality_min =
                    std::min(samples.remote_quality_min.value_or(*quality), *quality);
            samples.relay = stats->relay_pop;
            samples.remote_pop = stats->remote_pop;
            samples.route = stats->route;
        }
    }

    void report_latency_diagnostics() {
        const auto now = DiagnosticClock::now();
        if (now < next_diagnostics_log_)
            return;
        next_diagnostics_log_ = now + diagnostics_log_interval;
        const auto stages_snapshot = std::exchange(main_stage_samples_, {});
        const auto sleep = std::exchange(main_sleep_samples_, {});
        ReceiveDiagnosticSamples receive;
        {
            std::scoped_lock lock{receive_diagnostics_mutex_};
            receive = std::exchange(receive_diagnostics_.samples, {});
        }
        if (sessions_.empty())
            return;
        for (const auto& [connection, session] : sessions_)
            log_session_latency(connection, *session);
        const bool active = std::ranges::any_of(sessions_, [](const auto& entry) {
            return entry.second->tcp_state() == ChannelState::active ||
                   entry.second->udp_state() == ChannelState::active;
        });
        if (receive.polls > 0 && active) {
            std::string stages;
            for (std::size_t index = 0; index < loop_stage_names.size(); ++index) {
                const auto& stage =
                    index == static_cast<std::size_t>(LoopStage::receive_call) ||
                            index == static_cast<std::size_t>(LoopStage::receive_dispatch)
                        ? receive.stages[index]
                        : stages_snapshot[index];
                if (stage.count > 0)
                    stages += spdlog::fmt_lib::format(" {}_peak_ms={}", loop_stage_names[index],
                                                      latency_ms(stage));
            }
            diagnostics_logger_->info(
                "Network loop unix_ms={} lobby={} sessions={} poll_gap_avg_ms={} "
                "poll_gap_peak_ms={} "
                "polls={} empty_polls={} full_polls={} sdk_messages={} routed_messages={} "
                "drain_limit_hits={} sleep_peak_ms={} receive_wait_peak_ms={} "
                "receive_wait_overrun_peak_ms={} receive_timer={}{}",
                current_unix_ms(), lobby_manager_ ? lobby_manager_->lobby_id() : 0U,
                sessions_.size(), average_latency_ms(receive.poll_gap),
                latency_ms(receive.poll_gap), receive.polls, receive.empty_polls,
                receive.full_polls, receive.messages, receive.routed_messages,
                receive.drain_limit_hits, latency_ms(sleep), latency_ms(receive.sleep),
                latency_ms(receive.stages[static_cast<std::size_t>(LoopStage::sleep_overrun)]),
                !receive.high_resolution_timer   ? "n/a"
                : *receive.high_resolution_timer ? "high_resolution"
                                                 : "timeout",
                stages);
        }
        diagnostics_logger_->flush();
    }

    void drain_messages(const std::stop_token stop, std::optional<ReceiveWaitSample> wait) {
        for (std::size_t batch = 0; batch < receive_max_batches && !stop.stop_requested();
             ++batch) {
            const auto epoch = receive_diagnostics_epoch_.load(std::memory_order_relaxed);
            auto received = steam_transport_->receive_messages(receive_batch_size, epoch % 2 != 0);
            std::optional<ReceivePollContext> poll;
            if (received.finished_at) {
                std::scoped_lock lock{receive_diagnostics_mutex_};
                if (epoch == receive_diagnostics_epoch_.load(std::memory_order_relaxed)) {
                    if (batch == 0 && wait && receive_diagnostics_.last_poll) {
                        receive_diagnostics_.samples.sleep.add(wait->elapsed);
                        receive_diagnostics_.samples.high_resolution_timer = wait->high_resolution;
                        receive_diagnostics_.record(
                            LoopStage::sleep_overrun,
                            std::max(DiagnosticTime::zero(),
                                     wait->elapsed - receive_poll_interval));
                    }
                    poll = receive_diagnostics_.record_poll(received, receive_batch_size);
                }
            }
            std::size_t routed{};
            for (auto& message : received.messages) {
                if (stop.stop_requested())
                    return;
                std::scoped_lock lock{receive_sessions_mutex_};
                if (const auto session = sessions_.find(message.connection);
                    session != sessions_.end()) {
                    if (poll && epoch == receive_diagnostics_epoch_.load(std::memory_order_relaxed))
                        message.timing->poll = poll;
                    else
                        message.timing.reset();
                    session->second->receive_owned_wire_message(std::move(message.data),
                                                                message.timing);
                    ++routed;
                }
            }
            const bool full = received.sdk_message_count == receive_batch_size;
            if (poll) {
                const auto elapsed = DiagnosticClock::now() - *received.finished_at;
                std::scoped_lock lock{receive_diagnostics_mutex_};
                if (epoch == receive_diagnostics_epoch_.load(std::memory_order_relaxed)) {
                    receive_diagnostics_.record(
                        LoopStage::receive_dispatch,
                        std::chrono::duration_cast<DiagnosticTime>(elapsed));
                    receive_diagnostics_.samples.routed_messages += routed;
                    receive_diagnostics_.samples.drain_limit_hits +=
                        full && batch + 1 == receive_max_batches;
                }
            }
            if (!full)
                return;
        }
    }

    void prompt_for_lobby_id() {
        if (!lobby_prompt_visible_) {
            std::cout << "Enter Lobby ID: " << std::flush;
            lobby_prompt_visible_ = true;
        }
    }

    void poll_console_input() {
        if (role_ != Command::client || join_in_progress_ || lobby_manager_->lobby_id() != 0U) {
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
            // Commands can toggle collection during an iteration.
            const auto measure = [this](const LoopStage stage, auto&& operation) {
                if (!saved_config_.tcp_latency_diagnostics) {
                    operation();
                    return;
                }
                const auto started = DiagnosticClock::now();
                operation();
                if (saved_config_.tcp_latency_diagnostics)
                    main_stage_samples_[static_cast<std::size_t>(stage)].add(
                        std::chrono::duration_cast<DiagnosticTime>(DiagnosticClock::now() -
                                                                   started));
            };
            if (desktop_shell_)
                measure(LoopStage::desktop, [this] { desktop_shell_->pump(); });
            if (stop_requested_)
                break;
            measure(LoopStage::commands, [this] { drain_commands(); });
            if (steam_runtime_)
                measure(LoopStage::steam_callbacks, [this] { steam_runtime_->run_callbacks(); });
            check_receive_error();
            if (session_reset_pending_) {
                const auto recovery = role_ == Command::host ? "host" : "client";
                session_reset_pending_ = false;
                measure(LoopStage::session_reset, [this] { stop_session(); });
                phase_ = recovery;
            }
            if (stop_requested_) {
                break;
            }
            measure(LoopStage::requests, [this] {
                drain_status_page_open_request();
                if (steam_runtime_) {
                    drain_kick_requests();
                    drain_transport_close_requests();
                    drain_client_ready_requests();
                }
            });
            if (steam_runtime_) {
                if (saved_config_.tcp_latency_diagnostics) {
                    measure(LoopStage::steam_sample, [this] { poll_latency_diagnostics(); });
                    measure(LoopStage::reporting, [this] { report_latency_diagnostics(); });
                }
                measure(LoopStage::maintenance, [this] { poll_lobby_health(); });
                if (stop_requested_) {
                    break;
                }
                measure(LoopStage::maintenance, [this] {
                    poll_client_reconnect();
                    poll_pop_fallback();
                    load_friend_avatars();
                });
            }
            measure(LoopStage::status, [this] { poll_status_snapshot(); });
            if (!gui_mode_)
                measure(LoopStage::console, [this] { poll_console_input(); });
            if (!saved_config_.tcp_latency_diagnostics) {
                std::this_thread::sleep_for(main_loop_interval);
            } else {
                const auto before_sleep = DiagnosticClock::now();
                std::this_thread::sleep_for(main_loop_interval);
                const auto elapsed = std::chrono::duration_cast<DiagnosticTime>(
                    DiagnosticClock::now() - before_sleep);
                main_sleep_samples_.add(elapsed);
                main_stage_samples_[static_cast<std::size_t>(LoopStage::sleep_overrun)].add(
                    std::max(DiagnosticTime::zero(), elapsed - main_loop_interval));
            }
        }

        std::scoped_lock lock{async_error_mutex_};
        if (!async_error_.empty()) {
            fail(async_error_);
        }
    }

    void fail(std::string message, std::string code = "session_failed") {
        if (gui_mode_) {
            complete_command(code, message);
            last_error_code_ = std::move(code);
            last_error_detail_ = std::move(message);
            spdlog::error("{}", last_error_detail_);
            session_reset_pending_ = true;
            return;
        }
        if (exit_code_ == 0) {
            exit_code_ = 1;
            fatal_error_ = std::move(message);
            spdlog::critical("{}", fatal_error_);
            std::cerr << "Critical error: " << fatal_error_ << '\n';
        }
        next_reconnect_.reset();
        pop_fallback_active_ = false;
        pop_discovery_deadline_.reset();
        next_pop_attempt_.reset();
        pop_candidates_.clear();
        pop_candidate_index_ = 0U;
        stop_requested_ = true;
    }

    void trim_command_results() {
        while (command_results_.size() > 64U) {
            const auto completed = std::ranges::find_if(
                command_results_, [](const auto& result) { return result.state != "running"; });
            if (completed == command_results_.end())
                break;
            command_results_.erase(completed);
        }
    }

    void shutdown() noexcept {
        if (shutdown_started_) {
            return;
        }
        shutdown_started_ = true;
        stop_requested_ = true;
        stop_receive_thread();

        if (status_http_server_) {
            status_http_server_->stop();
        }
        if (http_work_guard_)
            http_work_guard_->reset();
        http_io_context_.stop();
        if (http_thread_.joinable())
            http_thread_.join();
        if (log_actions_)
            log_actions_->shutdown();
        client_delivery_.store({});
        if (client_listeners_)
            client_listeners_->stop();
        for (auto& [connection, session] : sessions_) {
            static_cast<void>(connection);
            session->stop();
        }
        if (work_guard_) {
            work_guard_->reset();
            work_guard_.reset();
        }
        io_threads_.clear();
        if (saved_config_.tcp_latency_diagnostics)
            for (const auto& [connection, session] : sessions_)
                log_session_latency(connection, *session);
        if (steam_transport_)
            steam_transport_->shutdown();
        if (lobby_manager_)
            lobby_manager_->leave_lobby();

        sessions_.clear();
        status_http_server_.reset();
        status_snapshot_.store({}, std::memory_order_release);
        client_listeners_.reset();
        steam_transport_.reset();
        lobby_manager_.reset();
        steam_runtime_.reset();
        signal_guard_.reset();
        desktop_shell_.reset();
        update_checker_.stop();

        if (logging_initialized_) {
            spdlog::info("Steam P2P Tunnel stopped");
            if (diagnostics_logger_) {
                diagnostics_logger_->flush();
                diagnostics_logger_.reset();
            }
            shutdown_logging();
            log_actions_.reset();
            log_file_.reset();
            logging_initialized_ = false;
        }
    }

    bool run_called_{};
    bool shutdown_started_{};
    bool logging_initialized_{};
    std::shared_ptr<LogFile> log_file_;
    std::unique_ptr<spdlog::logger> diagnostics_logger_;
    std::unique_ptr<LogActions> log_actions_;
    UpdateChecker update_checker_;
    CliOptions options_;
    Command role_{Command::gui};
    bool gui_mode_{};
    std::unique_ptr<DesktopShell> desktop_shell_;
    bool explicit_browser_open_pending_{};
    bool session_reset_pending_{};
    std::filesystem::path config_path_;
    std::string phase_{"choose"};
    std::string last_error_code_;
    std::string last_error_detail_;
    std::uint64_t pending_invite_{};
    asio::io_context http_io_context_;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>> http_work_guard_;
    std::jthread http_thread_;
    std::atomic<std::shared_ptr<ClientListeners>> client_delivery_;
    AppConfig config_;
    AppConfig saved_config_;
    std::uint64_t config_revision_{1};
    std::mutex command_mutex_;
    std::vector<ControlCommand> pending_commands_;
    std::vector<ControlResult> command_results_;
    std::string active_command_;
    std::optional<std::chrono::steady_clock::time_point> shutdown_deadline_;
    std::vector<std::pair<std::shared_ptr<StatusHttpServer>, std::chrono::steady_clock::time_point>>
        old_http_servers_;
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
    std::shared_ptr<ClientListeners> client_listeners_;
    std::shared_ptr<StatusHttpServer> status_http_server_;
    StatusPageOpener status_page_opener_;
    bool status_page_open_pending_{};
    std::unordered_map<HSteamNetConnection, std::shared_ptr<TunnelSession>> sessions_;
    // The main thread owns publication and removal. The reader locks only when dispatching.
    std::mutex receive_sessions_mutex_;
    std::jthread receive_thread_;
    std::mutex receive_error_mutex_;
    std::string receive_error_;
    std::atomic_uint64_t receive_diagnostics_epoch_{};
    std::mutex receive_diagnostics_mutex_;
    ReceiveDiagnostics receive_diagnostics_;
    std::unordered_map<HSteamNetConnection, SteamLatencySamples> steam_latency_samples_;
    LoopStageSamples main_stage_samples_{};
    LatencySamples main_sleep_samples_;
    std::chrono::steady_clock::time_point next_diagnostics_sample_{};
    std::chrono::steady_clock::time_point next_diagnostics_log_{};
    std::unordered_map<std::uint64_t, CachedNickname> nickname_cache_;
    std::unordered_set<std::uint64_t> kicked_members_;
    std::atomic<std::shared_ptr<const StatusSnapshot>> status_snapshot_;
    LobbyInvitations invitations_;
    FriendListSnapshot friend_list_;
    std::atomic<std::shared_ptr<const FriendListSnapshot>> published_friends_;
    std::size_t next_friend_avatar_{};
    unsigned friend_avatar_passes_{};
    bool friend_avatars_dirty_{};
    InviteClock::time_point next_friend_avatar_batch_{};
    InviteClock::time_point next_friend_avatar_publication_{};
    std::chrono::steady_clock::time_point next_status_snapshot_{};
    std::chrono::steady_clock::time_point next_lobby_health_check_{};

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
    std::mutex pending_ready_mutex_;
    std::vector<HSteamNetConnection> pending_client_ready_;
    std::mutex pending_kick_mutex_;
    std::vector<std::uint64_t> pending_kicks_;
};

Application::Application() : impl_{std::make_unique<Impl>()} {}

Application::~Application() = default;

int Application::run(const CliOptions& options) { return impl_->run(options); }

} // namespace steam_tunnel
