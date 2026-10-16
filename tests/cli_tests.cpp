#include "steam_tunnel/cli.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

TEST_CASE("Launching without a subcommand selects the browser interface") {
    REQUIRE(steam_tunnel::parse_cli({"steam-tunnel"}).command == steam_tunnel::Command::gui);
    const auto options = steam_tunnel::parse_cli({"steam-tunnel", "--config", "portable.json"});
    REQUIRE(options.command == steam_tunnel::Command::gui);
    REQUIRE(options.config_path == std::filesystem::path{"portable.json"});
}

TEST_CASE("Host command accepts target TCP server overrides") {
    const steam_tunnel::CliOptions options = steam_tunnel::parse_cli(
        {"steam-tunnel", "host", "--target-host", "server.lan", "--target-port", "25570"});

    REQUIRE(options.command == steam_tunnel::Command::host);
    REQUIRE(options.target_host == "server.lan");
    REQUIRE(options.target_port == 25570U);
}

TEST_CASE("Legacy target option names are rejected") {
    const std::string legacy_host_option = "--mine"
                                           "craft-host";
    const std::string legacy_port_option = "--mine"
                                           "craft-port";
    REQUIRE_THROWS_AS(
        steam_tunnel::parse_cli({"steam-tunnel", "host", legacy_host_option, "server"}),
        steam_tunnel::CliError);
    REQUIRE_THROWS_AS(
        steam_tunnel::parse_cli({"steam-tunnel", "host", legacy_port_option, "25565"}),
        steam_tunnel::CliError);
}

TEST_CASE("Configuration path is optional and explicit paths are retained") {
    const steam_tunnel::CliOptions defaults = steam_tunnel::parse_cli({"steam-tunnel", "client"});
    REQUIRE_FALSE(defaults.config_path);

    const steam_tunnel::CliOptions explicit_path =
        steam_tunnel::parse_cli({"steam-tunnel", "--config", "custom.json", "client"});
    REQUIRE(explicit_path.config_path == std::filesystem::path{"custom.json"});
}

TEST_CASE("Client command accepts a Lobby ID") {
    const steam_tunnel::CliOptions options =
        steam_tunnel::parse_cli({"steam-tunnel", "client", "--lobby", "109775241234567890"});

    REQUIRE(options.command == steam_tunnel::Command::client);
    REQUIRE(options.lobby_id == 109775241234567890ULL);
}

TEST_CASE("Connect lobby launch option maps to client mode") {
    const steam_tunnel::CliOptions options =
        steam_tunnel::parse_cli({"steam-tunnel", "+connect_lobby", "109775241234567890"});

    REQUIRE(options.command == steam_tunnel::Command::client);
    REQUIRE(options.lobby_id == 109775241234567890ULL);
}

TEST_CASE("Zero Lobby ID is rejected") {
    REQUIRE_THROWS_AS(steam_tunnel::parse_cli({"steam-tunnel", "client", "--lobby", "0"}),
                      steam_tunnel::CliError);
}

TEST_CASE("UTF-8 command line paths preserve Cyrillic Windows filenames") {
    const auto options = steam_tunnel::parse_cli({"steam-tunnel", "--config", "настройки.json"});
    REQUIRE(options.config_path == std::filesystem::path{L"настройки.json"});
}

TEST_CASE("Help request returns generated CLI documentation") {
    try {
        static_cast<void>(steam_tunnel::parse_cli({"steam-tunnel", "--help"}));
        FAIL("Help request did not interrupt command parsing");
    } catch (const steam_tunnel::CliHelp& help) {
        REQUIRE(std::string{help.what()}.find("SUBCOMMANDS:") != std::string::npos);
    }
}
