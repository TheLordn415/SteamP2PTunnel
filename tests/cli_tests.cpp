#include "steam_tunnel/cli.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

TEST_CASE("Host command accepts Minecraft overrides") {
    const steam_tunnel::CliOptions options = steam_tunnel::parse_cli(
        {"steam-tunnel", "host", "--minecraft-host", "server.lan", "--minecraft-port", "25570"});

    REQUIRE(options.command == steam_tunnel::Command::host);
    REQUIRE(options.minecraft_host == "server.lan");
    REQUIRE(options.minecraft_port == 25570U);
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

TEST_CASE("Help request returns generated CLI documentation") {
    try {
        static_cast<void>(steam_tunnel::parse_cli({"steam-tunnel", "--help"}));
        FAIL("Help request did not interrupt command parsing");
    } catch (const steam_tunnel::CliHelp& help) {
        REQUIRE(std::string{help.what()}.find("SUBCOMMANDS:") != std::string::npos);
    }
}
