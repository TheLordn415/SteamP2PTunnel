#include "steam_tunnel/config.hpp"

#include <Windows.h>
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

TEST_CASE("Missing configuration fields use safe defaults") {
    const steam_tunnel::AppConfig config = steam_tunnel::parse_config("{}");

    REQUIRE(config.steam_app_id == 480U);
    REQUIRE(config.target_host == "127.0.0.1");
    REQUIRE(config.target_port == 25565U);
    REQUIRE(config.max_clients == 8U);
    REQUIRE(config.pop_fallback_attempts == 3U);
    REQUIRE(config.web_ui_enabled);
    REQUIRE(config.web_ui_port == 8080U);
    REQUIRE(config.auto_open_browser);
    REQUIRE_FALSE(config.tcp_latency_diagnostics);
    REQUIRE(config.send_queue_mode == "auto");
    REQUIRE(steam_tunnel::effective_queue_limit(config) == 4194304U);
    REQUIRE(config.connection_type == steam_tunnel::ConnectionType::tcp);
}

TEST_CASE("Connection type accepts only the documented uppercase values") {
    REQUIRE(steam_tunnel::parse_config(R"({"connection_type":"TCP"})").connection_type ==
            steam_tunnel::ConnectionType::tcp);
    REQUIRE(steam_tunnel::parse_config(R"({"connection_type":"UDP"})").connection_type ==
            steam_tunnel::ConnectionType::udp);
    REQUIRE(steam_tunnel::parse_config(R"({"connection_type":"BOTH"})").connection_type ==
            steam_tunnel::ConnectionType::both);
    REQUIRE_THROWS_AS(steam_tunnel::parse_config(R"({"connection_type":"udp"})"),
                      steam_tunnel::ConfigError);
    REQUIRE_THROWS_AS(steam_tunnel::parse_config(R"({"connection_type":"QUIC"})"),
                      steam_tunnel::ConfigError);
    steam_tunnel::AppConfig invalid;
    invalid.connection_type = static_cast<steam_tunnel::ConnectionType>(255U);
    REQUIRE_THROWS_AS(steam_tunnel::validate_config(invalid), steam_tunnel::ConfigError);
}

TEST_CASE("Local browser interface can be disabled or moved to another port") {
    const steam_tunnel::AppConfig config = steam_tunnel::parse_config(R"({
        "web_ui_enabled": false,
        "web_ui_port": 9080
    })");

    REQUIRE_FALSE(config.web_ui_enabled);
    REQUIRE(config.web_ui_port == 9080U);
    REQUIRE_THROWS_AS(steam_tunnel::parse_config(R"({"web_ui_enabled":"yes"})"),
                      steam_tunnel::ConfigError);
    REQUIRE_THROWS_AS(steam_tunnel::parse_config(R"({"web_ui_port":0})"),
                      steam_tunnel::ConfigError);
}

TEST_CASE("Automatic browser opening is a strict boolean and defaults to enabled") {
    REQUIRE(steam_tunnel::parse_config("{}").auto_open_browser);
    REQUIRE(steam_tunnel::parse_config(R"({"auto_open_browser":true})").auto_open_browser);
    REQUIRE_FALSE(steam_tunnel::parse_config(R"({"auto_open_browser":false})").auto_open_browser);
    REQUIRE_THROWS_AS(steam_tunnel::parse_config(R"({"auto_open_browser":"yes"})"),
                      steam_tunnel::ConfigError);
    REQUIRE_THROWS_AS(steam_tunnel::parse_config(R"({"auto_open_browser":1})"),
                      steam_tunnel::ConfigError);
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

TEST_CASE("Target TCP destination and client capacity are configurable") {
    const steam_tunnel::AppConfig config = steam_tunnel::parse_config(R"({
        "target_host": "server.lan",
        "target_port": 25570,
        "max_clients": 5
    })");

    REQUIRE(config.target_host == "server.lan");
    REQUIRE(config.target_port == 25570U);
    REQUIRE(config.max_clients == 5U);
}

TEST_CASE("Unsafe wildcard destination is rejected") {
    REQUIRE_THROWS_AS(steam_tunnel::parse_config(R"({"target_host":"0.0.0.0"})"),
                      steam_tunnel::ConfigError);
}

TEST_CASE("Legacy target configuration keys are rejected") {
    const std::string legacy_host_key = "mine"
                                        "craft_host";
    const std::string legacy_port_key = "mine"
                                        "craft_port";
    REQUIRE_THROWS_AS(steam_tunnel::parse_config("{\"" + legacy_host_key + "\":\"server\"}"),
                      steam_tunnel::ConfigError);
    REQUIRE_THROWS_AS(steam_tunnel::parse_config("{\"" + legacy_port_key + "\":25565}"),
                      steam_tunnel::ConfigError);
}

TEST_CASE("Missing default configuration is created once and remains unchanged") {
    const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path path = std::filesystem::temp_directory_path() /
                                       ("steam-tunnel-config-" + std::to_string(suffix) + ".json");
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    steam_tunnel::create_default_config_if_missing(path);
    REQUIRE(std::filesystem::is_regular_file(path));
    const steam_tunnel::AppConfig created = steam_tunnel::load_config(path);
    REQUIRE(created.target_host == "127.0.0.1");
    REQUIRE(created.target_port == 25565U);
    REQUIRE(created.pop_fallback_attempts == 3U);

    std::ifstream before_input{path, std::ios::binary};
    std::ostringstream before;
    before << before_input.rdbuf();
    const nlohmann::json document = nlohmann::json::parse(before.str());
    REQUIRE(document.size() == 20U);
    REQUIRE_FALSE(document.contains("steam_app_id"));
    REQUIRE_FALSE(document.contains("expected_project_id"));
    REQUIRE(document.contains("lobby_type"));
    REQUIRE(document.at("connection_type") == "TCP");
    REQUIRE(document.contains("target_host"));
    REQUIRE(document.contains("target_port"));
    REQUIRE_FALSE(document.contains("client_bind_host"));
    REQUIRE(document.contains("client_port"));
    REQUIRE_FALSE(document.contains("client_port_range_end"));
    REQUIRE(document.contains("max_clients"));
    REQUIRE(document.contains("steam_virtual_port"));
    REQUIRE(document.contains("pop_fallback_attempts"));
    REQUIRE(document.contains("handshake_timeout_seconds"));
    REQUIRE(document.contains("idle_timeout_seconds"));
    REQUIRE(document.contains("send_queue_limit_bytes"));
    REQUIRE(document.at("send_queue_mode") == "auto");
    REQUIRE(document.contains("web_ui_enabled"));
    REQUIRE(document.contains("web_ui_port"));
    REQUIRE(document.at("auto_open_browser") == true);
    REQUIRE_FALSE(document.contains("status_page_enabled"));
    REQUIRE_FALSE(document.contains("status_page_port"));
    REQUIRE_FALSE(document.contains("auto_open_status_page"));
    REQUIRE(document.contains("log_level"));
    REQUIRE(document.at("tcp_latency_diagnostics") == false);
    steam_tunnel::create_default_config_if_missing(path);
    std::ifstream after_input{path, std::ios::binary};
    std::ostringstream after;
    after << after_input.rdbuf();
    REQUIRE(after.str() == before.str());

    std::filesystem::remove(path, ignored);
}

TEST_CASE("Default configuration creation does not create parent directories") {
    const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path missing_parent =
        std::filesystem::temp_directory_path() / ("steam-tunnel-missing-" + std::to_string(suffix));
    std::error_code ignored;
    std::filesystem::remove_all(missing_parent, ignored);

    REQUIRE_THROWS_AS(
        steam_tunnel::create_default_config_if_missing(missing_parent / "config.json"),
        steam_tunnel::ConfigError);
}

TEST_CASE("Unknown configuration key is rejected") {
    REQUIRE_THROWS_AS(steam_tunnel::parse_config(R"({"max_cliens":8})"), steam_tunnel::ConfigError);
}

TEST_CASE("Client capacity is limited to eight") {
    REQUIRE_THROWS_AS(steam_tunnel::parse_config(R"({"max_clients":9})"),
                      steam_tunnel::ConfigError);
}

TEST_CASE("Legacy configuration keeps custom values and defaults the queue mode to auto") {
    const auto config = steam_tunnel::parse_config(R"({"steam_app_id":480,
        "client_port_range_start":65000,"client_port_range_end":65010,
        "send_queue_limit_bytes":65536})");
    REQUIRE(config.client_port == 65000U);
    REQUIRE(config.send_queue_mode == "auto");
    REQUIRE(config.send_queue_limit_bytes == 65536U);
    REQUIRE(steam_tunnel::effective_queue_limit(config) == 4194304U);
    REQUIRE(steam_tunnel::parse_config(steam_tunnel::serialize_config(config)) == config);
    REQUIRE(steam_tunnel::client_port_search_end(65000) == 65100U);
    REQUIRE(steam_tunnel::client_port_search_end(65500) == 65535U);
    REQUIRE(steam_tunnel::client_port_search_end(65535) == 65535U);
}

TEST_CASE("An explicitly selected manual queue survives loading and saving") {
    const auto config = steam_tunnel::parse_config(
        R"({"send_queue_mode":"manual","send_queue_limit_bytes":65536})");
    REQUIRE(config.send_queue_mode == "manual");
    REQUIRE(steam_tunnel::effective_queue_limit(config) == 65536U);
    REQUIRE(steam_tunnel::parse_config(steam_tunnel::serialize_config(config)) == config);
}

TEST_CASE("Legacy browser settings migrate on save and retain the original backup") {
    const auto path =
        std::filesystem::temp_directory_path() /
        ("steam-tunnel-browser-config-" + std::to_string(GetCurrentProcessId()) + ".json");
    const std::string original = R"({"status_page_enabled":false,"status_page_port":9080,
        "auto_open_status_page":false,"send_queue_limit_bytes":65536})";
    {
        std::ofstream output{path, std::ios::binary};
        output << original;
    }
    const auto config = steam_tunnel::load_config(path);
    REQUIRE_FALSE(config.web_ui_enabled);
    REQUIRE(config.web_ui_port == 9080U);
    REQUIRE_FALSE(config.auto_open_browser);
    REQUIRE(config.send_queue_mode == "auto");
    steam_tunnel::save_config(path, config);
    REQUIRE(steam_tunnel::load_config(path) == config);
    std::ifstream input{path, std::ios::binary};
    const auto saved = nlohmann::json::parse(input);
    REQUIRE(saved.at("web_ui_enabled") == false);
    REQUIRE(saved.at("web_ui_port") == 9080U);
    REQUIRE(saved.at("auto_open_browser") == false);
    REQUIRE_FALSE(saved.contains("status_page_enabled"));
    REQUIRE_FALSE(saved.contains("status_page_port"));
    REQUIRE_FALSE(saved.contains("auto_open_status_page"));
    input.close();
    auto backup = path;
    backup += L".bak";
    std::ifstream backup_input{backup, std::ios::binary};
    std::ostringstream backup_contents;
    backup_contents << backup_input.rdbuf();
    REQUIRE(backup_contents.str() == original);
    backup_input.close();
    std::filesystem::remove(path);
    std::filesystem::remove(backup);
}

TEST_CASE("Legacy browser aliases remain strict and reject duplicate names") {
    for (const auto text : {R"({"status_page_enabled":"yes"})", R"({"status_page_port":0})",
                            R"({"status_page_port":65536})", R"({"auto_open_status_page":1})",
                            R"({"web_ui_enabled":true,"status_page_enabled":false})",
                            R"({"web_ui_port":8080,"status_page_port":9080})",
                            R"({"auto_open_browser":true,"auto_open_status_page":true})"}) {
        REQUIRE_THROWS_AS(steam_tunnel::parse_config(text), steam_tunnel::ConfigError);
    }
}

TEST_CASE("New editable settings reject unsafe values and preserve automatic defaults") {
    REQUIRE(steam_tunnel::effective_queue_limit(steam_tunnel::parse_config("{}")) == 4194304U);
    REQUIRE(steam_tunnel::parse_config(R"({"lobby_type":"private","language":"uk"})").language ==
            "uk");
    const auto diagnostics = steam_tunnel::parse_config(R"({"tcp_latency_diagnostics":true})");
    REQUIRE(diagnostics.tcp_latency_diagnostics);
    REQUIRE(steam_tunnel::parse_config(steam_tunnel::serialize_config(diagnostics)) == diagnostics);
    for (const auto text :
         {R"({"relay_mode":"manual"})", R"({"relay_pop":"../iad"})", R"({"language":"xx"})",
          R"({"send_queue_mode":"dynamic"})", R"({"client_port":0})", R"({"steam_app_id":481})",
          R"({"send_queue_limit_bytes":67108865})", R"({"target_port":18446744073709551615})",
          R"({"tcp_latency_diagnostics":"true"})", R"({"tcp_latency_diagnostics":1})"}) {
        REQUIRE_THROWS_AS(steam_tunnel::parse_config(text), steam_tunnel::ConfigError);
    }
}

TEST_CASE("Atomic settings saves preserve the original backup across repeated writes") {
    auto path =
        std::filesystem::temp_directory_path() /
        ("steam-tunnel-save-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".json");
    auto backup = path;
    backup += ".bak";
    steam_tunnel::create_default_config_if_missing(path);
    auto config = steam_tunnel::load_config(path);
    config.language = "ru";
    steam_tunnel::save_config(path, config);
    REQUIRE(steam_tunnel::load_config(path).language == "ru");
    REQUIRE(steam_tunnel::load_config(backup).language == "auto");
    config.language = "uk";
    steam_tunnel::save_config(path, config);
    REQUIRE(steam_tunnel::load_config(path).language == "uk");
    REQUIRE(steam_tunnel::load_config(backup).language == "auto");
    config.client_port = 0;
    REQUIRE_THROWS_AS(steam_tunnel::save_config(path, config), steam_tunnel::ConfigError);
    REQUIRE(steam_tunnel::load_config(path).language == "uk");
    std::filesystem::remove(path);
    std::filesystem::remove(backup);
}

TEST_CASE("Concurrent first launches only publish complete default configuration") {
    const auto path = std::filesystem::temp_directory_path() /
                      ("steam-tunnel-first-" + std::to_string(GetCurrentProcessId()) + ".json");
    std::vector<std::exception_ptr> errors(8);
    std::vector<std::jthread> writers;
    for (std::size_t index = 0; index < errors.size(); ++index) {
        writers.emplace_back([&, index] {
            try {
                steam_tunnel::create_default_config_if_missing(path);
                static_cast<void>(steam_tunnel::load_config(path));
            } catch (...) {
                errors[index] = std::current_exception();
            }
        });
    }
    writers.clear();
    for (const auto& error : errors)
        REQUIRE_FALSE(error);
    REQUIRE(steam_tunnel::load_config(path) == steam_tunnel::AppConfig{});
    std::filesystem::remove(path);
}

TEST_CASE("Failed atomic replacement preserves settings and permits a later retry") {
    const auto path = std::filesystem::temp_directory_path() /
                      ("steam-tunnel-locked-" + std::to_string(GetCurrentProcessId()) + ".json");
    steam_tunnel::create_default_config_if_missing(path);
    auto next = steam_tunnel::load_config(path);
    next.language = "uk";
    const HANDLE locked = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    REQUIRE(locked != INVALID_HANDLE_VALUE);
    const bool rejected = [&] {
        try {
            steam_tunnel::save_config(path, next);
            return false;
        } catch (const steam_tunnel::ConfigError&) {
            return true;
        }
    }();
    const bool closed = CloseHandle(locked) != FALSE;
    REQUIRE(closed);
    REQUIRE(rejected);
    REQUIRE(steam_tunnel::load_config(path).language == "auto");
    steam_tunnel::save_config(path, next);
    REQUIRE(steam_tunnel::load_config(path).language == "uk");
    std::filesystem::remove(path);
    auto backup = path;
    backup += L".bak";
    std::filesystem::remove(backup);
}
