#include "steam_tunnel/config.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("Missing configuration fields use safe defaults") {
    const steam_tunnel::AppConfig config = steam_tunnel::parse_config("{}");

    REQUIRE(config.steam_app_id == 480U);
    REQUIRE(config.minecraft_host == "127.0.0.1");
    REQUIRE(config.minecraft_port == 25565U);
    REQUIRE(config.max_clients == 8U);
    REQUIRE(config.pop_fallback_attempts == 3U);
}

TEST_CASE("POP fallback attempt count is configurable") {
    const steam_tunnel::AppConfig config =
        steam_tunnel::parse_config(R"({"pop_fallback_attempts":5})");

    REQUIRE(config.pop_fallback_attempts == 5U);
    REQUIRE_THROWS_AS(steam_tunnel::parse_config(R"({"pop_fallback_attempts":0})"),
                      steam_tunnel::ConfigError);
    REQUIRE_THROWS_AS(steam_tunnel::parse_config(R"({"pop_fallback_attempts":11})"),
                      steam_tunnel::ConfigError);
}

TEST_CASE("Minecraft destination and client capacity are configurable") {
    const steam_tunnel::AppConfig config = steam_tunnel::parse_config(R"({
        "minecraft_host": "minecraft.lan",
        "minecraft_port": 25570,
        "max_clients": 5
    })");

    REQUIRE(config.minecraft_host == "minecraft.lan");
    REQUIRE(config.minecraft_port == 25570U);
    REQUIRE(config.max_clients == 5U);
}

TEST_CASE("Unsafe wildcard destination is rejected") {
    REQUIRE_THROWS_AS(steam_tunnel::parse_config(R"({"minecraft_host":"0.0.0.0"})"),
                      steam_tunnel::ConfigError);
}

TEST_CASE("Unknown configuration key is rejected") {
    REQUIRE_THROWS_AS(steam_tunnel::parse_config(R"({"max_cliens":8})"), steam_tunnel::ConfigError);
}

TEST_CASE("Client capacity is limited to eight") {
    REQUIRE_THROWS_AS(steam_tunnel::parse_config(R"({"max_clients":9})"),
                      steam_tunnel::ConfigError);
}
