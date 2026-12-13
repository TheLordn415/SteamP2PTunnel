#include "steam_tunnel/log_actions.hpp"
#include "steam_tunnel/runtime_paths.hpp"
#include "steam_tunnel/status_http_server.hpp"

#include <Windows.h>
#include <spdlog/logger.h>
#include <spdlog/spdlog.h>

#include <asio/io_context.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// This standalone fixture exercises browser flows without contacting Steam or opening a tunnel.
int main(int argc, char* argv[]) {
    if (argc != 1 && argc != 2)
        return 2;
    const auto web_root = argc == 2 ? std::filesystem::path{argv[1]}
                                    : steam_tunnel::resolve_runtime_paths().status_web_root;
    asio::io_context io;
    const auto log_path =
        std::filesystem::temp_directory_path() /
        ("steam-tunnel-ui-fixture-" + std::to_string(GetCurrentProcessId()) + ".log");
    struct CleanupLog {
        std::filesystem::path path;
        ~CleanupLog() {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }
    } cleanup_log{log_path};
    auto log_file = std::make_shared<steam_tunnel::LogFile>(log_path);
    steam_tunnel::LogActions log_actions{log_file};
    spdlog::set_default_logger(
        std::make_shared<spdlog::logger>("UI fixture (simulated)", log_file->sink()));
    spdlog::set_level(spdlog::level::trace);
    spdlog::logger logger{"UI fixture (simulated)", log_file->sink()};
    logger.info(
        "Simulated fixture started. Steam connections are not real. Україна / Россия / English.");
    auto current = std::make_shared<steam_tunnel::StatusSnapshot>();
    current->application_version = "UI fixture";
    current->mode = "idle";
    current->local_steam_id = 76561198000000001ULL;
    current->local_nickname = "UI fixture (simulated)";
    current->config.auto_open_browser = false;
    current->relays_json =
        R"([{"code":"fra","ping_ms":28},{"code":"waw","ping_ms":37},{"code":"ams","ping_ms":45}])";
    std::atomic<std::shared_ptr<const steam_tunnel::StatusSnapshot>> published{current};
    std::atomic<std::shared_ptr<const steam_tunnel::FriendListSnapshot>> published_friends;
    steam_tunnel::LobbyInvitations invitations;
    std::mutex mutex;
    std::vector<steam_tunnel::ControlCommand> pending;
    auto server = std::make_shared<steam_tunnel::StatusHttpServer>(
        io, web_root, [&] { return published.load(); },
        steam_tunnel::StatusHttpServer::KickHandler{},
        [&](steam_tunnel::ControlCommand command) {
            std::scoped_lock lock{mutex};
            pending.push_back(std::move(command));
            return true;
        },
        [log_file](std::string_view cursor) { return log_file->read(cursor); },
        [&] { return published_friends.load(); });
    const auto port = server->start(49363);
    current->ui_url = "http://127.0.0.1:" + std::to_string(port) + "/";
    std::cout << current->ui_url << std::endl;
    std::jthread thread{[&] { io.run(); }};
    bool stop{};
    auto next_log = std::chrono::steady_clock::now();
    while (!stop) {
        if (std::chrono::steady_clock::now() >= next_log) {
            logger.info("UI fixture (simulated): live log update");
            next_log = std::chrono::steady_clock::now() + std::chrono::seconds{2};
        }
        auto updated = std::make_shared<steam_tunnel::StatusSnapshot>(*current);
        for (auto& completed : log_actions.take_results())
            for (auto& result : updated->operations)
                if (result.id == completed.id) {
                    result = std::move(completed);
                    break;
                }
        updated->log_operation_busy = log_actions.busy();
        current = std::move(updated);
        published.store(current);
        std::vector<steam_tunnel::ControlCommand> commands;
        {
            std::scoped_lock lock{mutex};
            commands.swap(pending);
        }
        for (const auto& command : commands) {
            auto next = std::make_shared<steam_tunnel::StatusSnapshot>(*current);
            steam_tunnel::ControlResult result{command.id, "succeeded"};
            if (command.config && command.revision != next->config_revision) {
                result.state = "failed";
                result.error_code = "settings_conflict";
            } else {
                if (command.config) {
                    if (next->mode == "host" && next->lobby_id != 0 &&
                        steam_tunnel::settings_interrupt_session(next->config, *command.config,
                                                                 true))
                        ++next->lobby_id;
                    next->config = *command.config;
                    ++next->config_revision;
                }
                using steam_tunnel::ControlAction;
                if (command.action == ControlAction::copy_logs ||
                    command.action == ControlAction::save_logs) {
                    if (log_actions.submit(command.action, command.id, next->config.language))
                        result.state = "running";
                    else {
                        result.state = "failed";
                        result.error_code = "log_operation_busy";
                    }
                } else if (command.action == ControlAction::load_friends ||
                           command.action == ControlAction::invite_friend) {
                    if (next->mode != "host" || next->lobby_id != command.lobby_id) {
                        result.error_code = "friends_lobby_changed";
                    } else {
                        invitations.begin_lobby(next->lobby_id);
                        auto list = std::make_shared<steam_tunnel::FriendListSnapshot>();
                        list->lobby_id = next->lobby_id;
                        auto avatar = std::make_shared<steam_tunnel::FriendAvatar>();
                        for (std::size_t index = 0; index < avatar->size(); index += 4) {
                            (*avatar)[index] = 75;
                            (*avatar)[index + 1] = 180;
                            (*avatar)[index + 2] = 140;
                        }
                        list->friends = {
                            {.steam_id = 76561198000000002ULL, .nickname = "Друг із довгим ім’ям", .online = true},
                            {.steam_id = 76561198000000003ULL, .nickname = "Alex", .online = true, .avatar = avatar},
                            {.steam_id = 76561198000000004ULL, .nickname = "ОЛЕКСІЙ — дуже довгий нік гравця для тесту", .online = true},
                            {.steam_id = 76561198000000005ULL, .nickname = "Alex", .online = false},
                            {.steam_id = 76561198000000006ULL, .nickname = "<b>Offline</b>", .online = false},
                        };
                        if (command.action == ControlAction::invite_friend) {
                            const auto match = std::ranges::find(list->friends, command.friend_id,
                                                                 &steam_tunnel::SteamFriend::steam_id);
                            result.error_code = invitations.send(
                                command.lobby_id, command.friend_id, match != list->friends.end(),
                                command.friend_id == 76561198000000002ULL, false,
                                steam_tunnel::InviteClock::now(),
                                [&] { return command.friend_id != 76561198000000006ULL; });
                        }
                        for (auto& buddy : list->friends)
                            buddy.invite_again_at = invitations.invite_again_at(buddy.steam_id);
                        published_friends.store(std::move(list));
                    }
                    if (!result.error_code.empty())
                        result.state = "failed";
                } else if (command.action == ControlAction::host ||
                           command.action == ControlAction::join) {
                    const bool host = command.action == ControlAction::host;
                    next->mode = host ? "host" : "client";
                    next->phase = "lobby";
                    next->lobby_id = host ? 109775241234567890ULL : command.lobby_id;
                    next->local_port = host ? 0U
                                            : static_cast<std::uint16_t>(
                                                  next->config.client_port +
                                                  (next->config.client_port < 65535 ? 1 : 0));
                    next->session_status = "active";
                    next->tunnel_type = "both";
                    next->players = {
                        {.steam_id = 76561198000000001ULL,
                         .nickname = "UI fixture (simulated)",
                         .lobby_member = true,
                         .host = host,
                         .connection_state = steam_tunnel::PlayerConnectionState::active,
                         .ping_ms = 34,
                         .local_connection_quality = .99F,
                         .pending_reliable_bytes = 2048,
                         .relay_pop = "fra",
                         .tcp_state = "active",
                         .udp_state = "idle",
                         .bytes_sent = 1048576},
                        {.steam_id = 76561198000000002ULL,
                         .nickname = "Друг із довгим ім’ям · simulated",
                         .lobby_member = true,
                         .host = !host,
                         .connection_state = steam_tunnel::PlayerConnectionState::active,
                         .ping_ms = 52,
                         .local_connection_quality = .98F,
                         .pending_reliable_bytes = 1024,
                         .relay_pop = "waw",
                         .tcp_state = "active",
                         .udp_state = "active",
                         .bytes_received = 2097152}};
                } else if (command.action == ControlAction::client ||
                           command.action == ControlAction::leave ||
                           command.action == ControlAction::cancel) {
                    next->mode = command.action == ControlAction::client ? "client" : "idle";
                    next->phase = command.action == ControlAction::client ? "client" : "choose";
                    next->lobby_id = 0;
                    next->players.clear();
                } else if (command.action == ControlAction::kick) {
                    for (auto& player : next->players)
                        if (player.steam_id == command.lobby_id)
                            player.connection_state = steam_tunnel::PlayerConnectionState::kicked;
                } else if (command.action == ControlAction::shutdown)
                    stop = true;
            }
            if (current->lobby_id != next->lobby_id) {
                published_friends.store({});
                invitations.begin_lobby(next->lobby_id);
            }
            next->operations.push_back(std::move(result));
            next->generated_at = std::chrono::system_clock::now();
            current = std::move(next);
            published.store(current);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{250});
    server->stop();
    io.stop();
    log_actions.shutdown();
    spdlog::shutdown();
}
