#include "steam_tunnel/status_http_server.hpp"

#include <asio/io_context.hpp>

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
    if (argc != 2)
        return 2;
    asio::io_context io;
    auto current = std::make_shared<steam_tunnel::StatusSnapshot>();
    current->application_version = "UI fixture";
    current->mode = "idle";
    current->local_steam_id = 76561198000000001ULL;
    current->local_nickname = "UI fixture (simulated)";
    current->config.auto_open_status_page = false;
    current->relays_json =
        R"([{"code":"fra","ping_ms":28},{"code":"waw","ping_ms":37},{"code":"ams","ping_ms":45}])";
    std::atomic<std::shared_ptr<const steam_tunnel::StatusSnapshot>> published{current};
    std::mutex mutex;
    std::vector<steam_tunnel::ControlCommand> pending;
    auto server = std::make_shared<steam_tunnel::StatusHttpServer>(
        io, argv[1], [&] { return published.load(); },
        steam_tunnel::StatusHttpServer::KickHandler{},
        [&](steam_tunnel::ControlCommand command) {
            std::scoped_lock lock{mutex};
            pending.push_back(std::move(command));
            return true;
        });
    const auto port = server->start(49363);
    current->ui_url = "http://127.0.0.1:" + std::to_string(port) + "/";
    std::cout << current->ui_url << std::endl;
    std::jthread thread{[&] { io.run(); }};
    bool stop{};
    while (!stop) {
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
                if (command.action == ControlAction::host ||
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
}
