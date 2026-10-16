#include "steam_tunnel/cli.hpp"

#include <CLI/CLI.hpp>

#include <limits>
#include <utility>

namespace steam_tunnel {
namespace {

void normalize_connect_lobby(std::vector<std::string>& arguments) {
    if (arguments.size() >= 2 && arguments[1] == "+connect_lobby") {
        if (arguments.size() != 3) {
            throw CliError("+connect_lobby requires exactly one Lobby ID");
        }

        arguments = {std::move(arguments.front()), "client", "--lobby", std::move(arguments[2])};
    }
}

} // namespace

CliOptions parse_cli(std::vector<std::string> arguments) {
    if (arguments.empty()) {
        throw CliError("Missing executable name");
    }

    normalize_connect_lobby(arguments);

    CliOptions result;
    std::string config_path;
    std::string target_host;
    std::uint16_t target_port{};
    std::uint64_t lobby_id{};
    std::uint16_t local_port{};

    CLI::App app{"TCP and UDP tunnel over SteamNetworkingSockets", "steam-tunnel"};
    app.require_subcommand(0, 1);
    CLI::Option* config_option = app.add_option("--config", config_path, "Path to config.json");

    CLI::App* host = app.add_subcommand("host", "Create a Steam Lobby and host a tunnel");
    CLI::Option* target_host_option =
        host->add_option("--target-host", target_host, "Target endpoint host");
    CLI::Option* target_port_option =
        host->add_option("--target-port", target_port, "Target endpoint port")
            ->check(CLI::Range(1, 65535));
    host->fallthrough();

    CLI::App* client = app.add_subcommand("client", "Join a Steam Lobby and expose a local port");
    CLI::Option* lobby_option = client->add_option("--lobby", lobby_id, "Steam Lobby ID");
    CLI::Option* local_port_option =
        client->add_option("--local-port", local_port, "Diagnostic local port override")
            ->check(CLI::Range(1, 65535));
    client->fallthrough();

    CLI::App* check_steam = app.add_subcommand("check-steam", "Validate Steam availability");
    check_steam->fallthrough();
    CLI::App* version = app.add_subcommand("version", "Print the application version");
    version->fallthrough();

    std::vector<char*> raw_arguments;
    raw_arguments.reserve(arguments.size());
    for (std::string& argument : arguments) {
        raw_arguments.push_back(argument.data());
    }

    try {
        app.parse(static_cast<int>(raw_arguments.size()), raw_arguments.data());
    } catch (const CLI::CallForHelp&) {
        throw CliHelp(app.help());
    } catch (const CLI::ParseError& error) {
        throw CliError(error.what());
    }

    if (config_option->count() != 0U) {
        result.config_path =
            std::filesystem::path{std::u8string{config_path.begin(), config_path.end()}};
    }

    if (*host) {
        result.command = Command::host;
        if (target_host_option->count() != 0U) {
            result.target_host = std::move(target_host);
        }
        if (target_port_option->count() != 0U) {
            result.target_port = target_port;
        }
    } else if (*client) {
        result.command = Command::client;
        if (lobby_option->count() != 0U) {
            if (lobby_id == 0) {
                throw CliError("Lobby ID must be nonzero");
            }
            result.lobby_id = lobby_id;
        }
        if (local_port_option->count() != 0U) {
            result.local_port = local_port;
        }
    } else if (*check_steam) {
        result.command = Command::check_steam;
    } else if (*version) {
        result.command = Command::version;
    } else {
        result.command = Command::gui;
    }

    return result;
}

} // namespace steam_tunnel
