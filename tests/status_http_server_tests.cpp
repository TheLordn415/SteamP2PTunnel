#include "steam_tunnel/status_http_server.hpp"

#include <asio/connect.hpp>
#include <asio/io_context.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/read.hpp>
#include <asio/write.hpp>
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>

namespace {

class TemporaryWebRoot final {
  public:
    TemporaryWebRoot() {
        const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
        root_ =
            std::filesystem::temp_directory_path() / ("steam-tunnel-web-" + std::to_string(suffix));
        std::filesystem::create_directory(root_);
        write(
            "index.html",
            R"(<!doctype html><link rel="stylesheet" href="/styles.css"><script src="/app.js" defer></script><h1>Steam P2P Tunnel</h1>)");
        write("styles.css", "body { color: white; }");
        write("app.js", "fetch('/api/status');");
        std::filesystem::create_directory(root_ / "assets");
        write("assets/logo.png", std::string(1024U * 1024U + 17U, '\0'));
        write("assets/copy.svg", "<svg id='copy'/>");
        write("assets/check.svg", "<svg id='check'/>");
        write("assets/friends.svg", "<svg id='friends'/>");
        write("assets/invite.svg", "<svg id='invite'/>");
        write("assets/power.svg", "<svg id='power'/>");
        write("assets/unlisted.svg", "<svg id='unlisted'/>");
    }

    ~TemporaryWebRoot() {
        std::error_code ignored;
        std::filesystem::remove_all(root_, ignored);
    }

    TemporaryWebRoot(const TemporaryWebRoot&) = delete;
    TemporaryWebRoot& operator=(const TemporaryWebRoot&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return root_; }

  private:
    void write(const std::filesystem::path& filename, const std::string_view contents) const {
        std::ofstream output{root_ / filename, std::ios::binary};
        output << contents;
    }

    std::filesystem::path root_;
};

std::string request(const std::uint16_t port, const std::string& target,
                    const std::string_view method = "GET", const std::string_view headers = {},
                    const std::string_view body = {}) {
    asio::io_context io_context;
    asio::ip::tcp::socket socket{io_context};
    socket.connect({asio::ip::address_v4::loopback(), port});
    const std::string message = std::string{method} + " " + target +
                                " HTTP/1.1\r\nHost: 127.0.0.1\r\n" + std::string{headers} + "\r\n" +
                                std::string{body};
    asio::write(socket, asio::buffer(message));

    std::string response;
    std::array<char, 2048> buffer{};
    std::error_code error;
    for (;;) {
        const std::size_t size = socket.read_some(asio::buffer(buffer), error);
        response.append(buffer.data(), size);
        if (error == asio::error::eof) {
            break;
        }
        REQUIRE_FALSE(error);
    }
    return response;
}

} // namespace

TEST_CASE("Steam friends and avatars are scoped to the active host lobby and protected") {
    using namespace steam_tunnel;
    using Json = nlohmann::json;
    asio::io_context io;
    TemporaryWebRoot root;
    auto host = std::make_shared<StatusSnapshot>();
    host->mode = "host";
    host->phase = "lobby";
    host->lobby_id = 13;
    std::atomic<std::shared_ptr<const StatusSnapshot>> status{host};
    auto pixels = std::make_shared<FriendAvatar>();
    (*pixels)[0] = 255;
    auto roster = std::make_shared<FriendListSnapshot>();
    roster->lobby_id = 13;
    roster->friends = {{.steam_id = 76561198000000003ULL, .nickname = "<b>Друг</b>", .online = true,
                       .avatar = pixels}};
    auto server = std::make_shared<StatusHttpServer>(
        io, root.path(), [&] { return status.load(); }, StatusHttpServer::KickHandler{},
        StatusHttpServer::ControlHandler{}, StatusHttpServer::LogProvider{}, [roster] { return roster; });
    const auto port = server->start(0);
    std::jthread thread{[&] { io.run(); }};
    struct Cleanup {
        asio::io_context& io;
        ~Cleanup() { io.stop(); }
    } cleanup{io};
    const auto body = [](const std::string& response) { return response.substr(response.find("\r\n\r\n") + 4); };
    const auto token = Json::parse(body(request(port, "/api/bootstrap"))).at("control_token").get<std::string>();
    const auto auth = "X-Steam-Tunnel-Token: " + token + "\r\n";
    const std::string avatar = "/api/friends/avatar/76561198000000003";
    CHECK(request(port, "/api/friends").starts_with("HTTP/1.1 403"));
    CHECK(request(port, avatar).starts_with("HTTP/1.1 403"));
    CHECK(request(port, avatar, "GET", auth + "Origin: https://unrelated.example\r\n")
              .starts_with("HTTP/1.1 403"));
    CHECK(request(port, "/api/friends", "GET", auth + "Host: unrelated.example\r\n")
              .starts_with("HTTP/1.1 403"));
    const auto doc = Json::parse(body(request(port, "/api/friends", "GET", auth)));
    CHECK(doc["lobby_id"] == "13");
    CHECK(doc["friends"][0]["nickname"] == "<b>Друг</b>");
    CHECK(doc["friends"][0]["steam_id"] == "76561198000000003");
    CHECK_FALSE(Json::parse(body(request(port, "/api/status"))).contains("friends"));
    const auto image = request(port, avatar, "GET", auth);
    CHECK(image.find("Content-Type: image/bmp\r\n") != std::string::npos);
    const auto bitmap = body(image);
    REQUIRE(bitmap.size() == 54 + 32 * 32 * 3);
    CHECK(bitmap.starts_with("BM"));
    CHECK(static_cast<unsigned char>(bitmap[54 + 31 * 96 + 2]) == 255);
    CHECK(request(port, "/api/friends/avatar/13", "GET", auth).starts_with("HTTP/1.1 404"));
    auto changed = std::make_shared<StatusSnapshot>(*host);
    changed->lobby_id = 14;
    status.store(changed);
    CHECK(request(port, "/api/friends", "GET", auth).starts_with("HTTP/1.1 404"));
    CHECK(request(port, avatar, "GET", auth).starts_with("HTTP/1.1 404"));
}

TEST_CASE(
    "Live logs require authentication and only expose the active file in bounded increments") {
    asio::io_context io;
    TemporaryWebRoot root;
    const auto source = root.path() / "active.log";
    auto file = std::make_shared<steam_tunnel::LogFile>(source);
    auto snapshot = std::make_shared<steam_tunnel::StatusSnapshot>();
    auto server = std::make_shared<steam_tunnel::StatusHttpServer>(
        io, root.path(), [snapshot] { return snapshot; },
        steam_tunnel::StatusHttpServer::KickHandler{},
        steam_tunnel::StatusHttpServer::ControlHandler{},
        [file](auto cursor) { return file->read(cursor); });
    const auto port = server->start(0);
    std::jthread thread{[&] { io.run(); }};
    struct Cleanup {
        std::shared_ptr<steam_tunnel::StatusHttpServer> server;
        asio::io_context& io;
        ~Cleanup() {
            server->stop();
            io.stop();
        }
    } cleanup{server, io};
    const auto boot = request(port, "/api/bootstrap");
    const auto token = nlohmann::json::parse(boot.substr(boot.find("\r\n\r\n") + 4))
                           .at("control_token")
                           .get<std::string>();
    const auto auth = "X-Steam-Tunnel-Token: " + token + "\r\n";
    REQUIRE(request(port, "/api/logs").starts_with("HTTP/1.1 403"));
    REQUIRE(request(port, "/api/logs", "GET", "X-Steam-Tunnel-Token: wrong\r\n")
                .starts_with("HTTP/1.1 403"));
    REQUIRE(request(port, "/api/logs", "GET", auth + "Host: attacker.example\r\n")
                .starts_with("HTTP/1.1 403"));
    REQUIRE(request(port, "/api/logs", "GET", auth + "Origin: https://other.example\r\n")
                .starts_with("HTTP/1.1 403"));
    REQUIRE(request(port, "/api/logs?path=config.json", "GET", auth).starts_with("HTTP/1.1 400"));
    REQUIRE(request(port, "/api/logs?cursor=../x", "GET", auth).starts_with("HTTP/1.1 400"));
    const std::string content = "<script>window.injected=true</script> Україна 😀\n";
    {
        std::ofstream output{source, std::ios::binary | std::ios::app};
        output << content;
    }
    const auto response = request(port, "/api/logs", "GET", auth);
    REQUIRE(response.starts_with("HTTP/1.1 200"));
    const auto result = nlohmann::json::parse(response.substr(response.find("\r\n\r\n") + 4));
    REQUIRE(result.at("text") == content);
    REQUIRE(result.at("filename") == "active.log");
    const auto cursor = result.at("next_cursor").get<std::string>();
    const auto next = request(port, "/api/logs?cursor=" + cursor, "GET", auth);
    REQUIRE(nlohmann::json::parse(next.substr(next.find("\r\n\r\n") + 4)).at("text") == "");
    auto encoded_cursor = cursor;
    encoded_cursor.replace(encoded_cursor.find(':'), 1, "%3A");
    const auto encoded =
        request(port, "/api/logs?cursor=" + encoded_cursor, "GET",
                auth + "Origin: http://127.0.0.1:" + std::to_string(port) + "\r\n");
    REQUIRE(encoded.starts_with("HTTP/1.1 200"));
    REQUIRE(nlohmann::json::parse(encoded.substr(encoded.find("\r\n\r\n") + 4)).at("text") == "");
    REQUIRE(request(port, "/api/logs?cursor=%3", "GET", auth).starts_with("HTTP/1.1 400"));
    REQUIRE(request(port, "/api/logs?cursor=%GG", "GET", auth).starts_with("HTTP/1.1 400"));
    REQUIRE(steam_tunnel::parse_control_command(R"({"id":"copy","action":"copy_logs"})").action ==
            steam_tunnel::ControlAction::copy_logs);
    REQUIRE(steam_tunnel::parse_control_command(R"({"id":"save","action":"save_logs"})").action ==
            steam_tunnel::ControlAction::save_logs);
}

TEST_CASE("JSON controls require an origin and token and read fragmented bodies") {
    asio::io_context io;
    TemporaryWebRoot root;
    auto snapshot = std::make_shared<steam_tunnel::StatusSnapshot>();
    std::atomic_uint accepted{};
    const auto server = std::make_shared<steam_tunnel::StatusHttpServer>(
        io, root.path(), [snapshot] { return snapshot; },
        steam_tunnel::StatusHttpServer::KickHandler{},
        [&](steam_tunnel::ControlCommand c) {
            if (c.action == steam_tunnel::ControlAction::leave)
                ++accepted;
            if (c.action == steam_tunnel::ControlAction::check_updates)
                accepted += 2;
            return true;
        });
    const auto port = server->start(0);
    std::jthread thread{[&] { io.run(); }};
    struct Cleanup {
        std::shared_ptr<steam_tunnel::StatusHttpServer> server;
        asio::io_context& io;
        ~Cleanup() {
            server->stop();
            io.stop();
        }
    } cleanup{server, io};
    const auto response = request(port, "/api/bootstrap");
    const auto json = nlohmann::json::parse(response.substr(response.find("\r\n\r\n") + 4));
    const auto token = json.at("control_token").get<std::string>();
    REQUIRE(token.size() == 32U);
    const std::string body = R"({"action":"leave","id":"fragmented"})";
    const auto content =
        "Content-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) + "\r\n";
    const auto auth = "Origin: http://127.0.0.1:" + std::to_string(port) +
                      "\r\nX-Steam-Tunnel-Token: " + token + "\r\n";
    REQUIRE(request(port, "/api/commands", "POST", content, body).starts_with("HTTP/1.1 403"));
    REQUIRE(request(port, "/api/commands", "POST",
                    content + "Origin: https://attacker.example\r\nX-Steam-Tunnel-Token: " + token +
                        "\r\n",
                    body)
                .starts_with("HTTP/1.1 403"));
    REQUIRE(request(port, "/api/commands", "POST", content + auth + "Content-Length: 1\r\n", body)
                .starts_with("HTTP/1.1 400"));
    REQUIRE(request(port, "/api/commands", "POST", "Content-Length: 32769\r\n")
                .starts_with("HTTP/1.1 413"));
    REQUIRE(request(port, "/api/status", "GET", "Host: attacker.example\r\n")
                .starts_with("HTTP/1.1 403"));
    REQUIRE(accepted == 0U);
    asio::io_context client_io;
    asio::ip::tcp::socket socket{client_io};
    socket.connect({asio::ip::address_v4::loopback(), port});
    const auto headers =
        "POST /api/commands HTTP/1.1\r\nHost: 127.0.0.1\r\n" + content + auth + "\r\n";
    asio::write(socket, asio::buffer(headers));
    asio::write(socket, asio::buffer(body.data(), 5U));
    asio::write(socket, asio::buffer(body.data() + 5U, body.size() - 5U));
    std::string reply;
    std::array<char, 1024> bytes{};
    std::error_code error;
    while (!error) {
        const auto count = socket.read_some(asio::buffer(bytes), error);
        reply.append(bytes.data(), count);
    }
    REQUIRE(error == asio::error::eof);
    REQUIRE(reply.starts_with("HTTP/1.1 202 Accepted"));
    REQUIRE(accepted == 1U);

    const std::string update = R"({"action":"check_updates","id":"manual-update"})";
    const auto update_headers =
        "Content-Type: application/json\r\nContent-Length: " + std::to_string(update.size()) + "\r\n";
    CHECK(request(port, "/api/commands", "POST", update_headers, update)
              .starts_with("HTTP/1.1 403"));
    CHECK(request(port, "/api/commands", "POST", update_headers + auth, update)
              .starts_with("HTTP/1.1 202"));
    CHECK(accepted == 3U);
}

TEST_CASE("Status HTTP server exposes web assets and immutable JSON snapshot") {
    asio::io_context io_context;
    const TemporaryWebRoot web_root;
    const auto snapshot = std::make_shared<steam_tunnel::StatusSnapshot>();
    snapshot->application_version = "0.4.2";
    snapshot->mode = "host";
    snapshot->lobby_id = 109775241234567890ULL;
    snapshot->config.web_ui_enabled = false;
    snapshot->config.web_ui_port = 9080;
    snapshot->config.auto_open_browser = false;
    snapshot->players.push_back({
        .steam_id = 76561198000000001ULL,
        .nickname = "Player",
        .lobby_member = true,
        .connection_state = steam_tunnel::PlayerConnectionState::active,
        .ping_ms = 31,
    });
    const auto server = std::make_shared<steam_tunnel::StatusHttpServer>(
        io_context, web_root.path(), [snapshot] { return snapshot; });
    const std::uint16_t port = server->start(0U);
    std::jthread io_thread{[&] { io_context.run(); }};

    const std::string page = request(port, "/");
    REQUIRE(page.starts_with("HTTP/1.1 200 OK"));
    REQUIRE(page.find("Steam P2P Tunnel") != std::string::npos);
    REQUIRE(page.find("/styles.css") != std::string::npos);
    REQUIRE(page.find("/app.js") != std::string::npos);
    REQUIRE(page.find("script-src 'self'") != std::string::npos);
    REQUIRE(page.find("'unsafe-inline'") == std::string::npos);

    const std::string styles = request(port, "/styles.css");
    REQUIRE(styles.starts_with("HTTP/1.1 200 OK"));
    REQUIRE(styles.find("text/css; charset=utf-8") != std::string::npos);
    REQUIRE(styles.find("body { color: white; }") != std::string::npos);

    const std::string script = request(port, "/app.js");
    REQUIRE(script.starts_with("HTTP/1.1 200 OK"));
    REQUIRE(script.find("text/javascript; charset=utf-8") != std::string::npos);
    REQUIRE(script.find("fetch('/api/status');") != std::string::npos);

    const std::string status = request(port, "/api/status");
    REQUIRE(status.starts_with("HTTP/1.1 200 OK"));
    REQUIRE(status.find("application/json; charset=utf-8") != std::string::npos);
    REQUIRE(status.find("109775241234567890") != std::string::npos);
    REQUIRE(status.find("\"ping_ms\":31") != std::string::npos);
    const auto logo = request(port, "/assets/logo.png");
    REQUIRE(logo.starts_with("HTTP/1.1 200 OK"));
    REQUIRE(logo.find("Content-Type: image/png") != std::string::npos);
    REQUIRE(logo.size() - logo.find("\r\n\r\n") - 4U == 1024U * 1024U + 17U);
    for (const std::string icon : {"copy", "check", "friends", "invite", "power"}) {
        const auto response = request(port, "/assets/" + icon + ".svg");
        REQUIRE(response.starts_with("HTTP/1.1 200 OK"));
        REQUIRE(response.find("Content-Type: image/svg+xml") != std::string::npos);
        REQUIRE(response.ends_with("<svg id='" + icon + "'/>"));
    }
    REQUIRE(request(port, "/assets/unlisted.svg").starts_with("HTTP/1.1 404"));
    REQUIRE(request(port, "/assets/../styles.css").starts_with("HTTP/1.1 404"));
    {
        std::ofstream oversized{web_root.path() / "assets/logo.png", std::ios::binary};
        oversized << std::string(4U * 1024U * 1024U + 1U, '\0');
    }
    REQUIRE(request(port, "/assets/logo.png").starts_with("HTTP/1.1 404"));

    const auto settings_response = request(port, "/api/config");
    REQUIRE(settings_response.starts_with("HTTP/1.1 200 OK"));
    const auto settings =
        nlohmann::json::parse(settings_response.substr(settings_response.find("\r\n\r\n") + 4));
    const auto& config = settings.at("config");
    REQUIRE(config.at("send_queue_mode") == "auto");
    REQUIRE(config.at("web_ui_enabled") == false);
    REQUIRE(config.at("web_ui_port") == 9080U);
    REQUIRE(config.at("auto_open_browser") == false);
    REQUIRE(config.at("tcp_latency_diagnostics") == false);
    REQUIRE_FALSE(config.contains("status_page_enabled"));
    REQUIRE_FALSE(config.contains("status_page_port"));
    REQUIRE_FALSE(config.contains("auto_open_status_page"));

    const std::string missing = request(port, "/missing");
    REQUIRE(missing.starts_with("HTTP/1.1 404 Not Found"));

    server->stop();
    io_context.stop();
}

TEST_CASE("Status HTTP server reports unavailable snapshot without dereferencing it") {
    asio::io_context io_context;
    const TemporaryWebRoot web_root;
    const auto server =
        std::make_shared<steam_tunnel::StatusHttpServer>(io_context, web_root.path(), [] {
            return std::shared_ptr<const steam_tunnel::StatusSnapshot>{};
        });
    const std::uint16_t port = server->start(0U);
    std::jthread io_thread{[&] { io_context.run(); }};

    const std::string response = request(port, "/api/status");
    REQUIRE(response.starts_with("HTTP/1.1 503 Service Unavailable"));

    server->stop();
    io_context.stop();
}

TEST_CASE("Status HTTP server accepts protected Host kick controls") {
    asio::io_context io_context;
    const TemporaryWebRoot web_root;
    const auto snapshot = std::make_shared<steam_tunnel::StatusSnapshot>();
    snapshot->mode = "host";
    snapshot->lobby_id = 109775241234567890ULL;
    snapshot->players.push_back({
        .steam_id = 76561198000000001ULL,
        .nickname = "Player",
        .lobby_member = true,
        .host = false,
    });
    snapshot->players.push_back({
        .steam_id = 76561198000000002ULL,
        .nickname = "Host",
        .lobby_member = true,
        .host = true,
    });
    std::atomic_uint64_t requested_id{};
    const auto server = std::make_shared<steam_tunnel::StatusHttpServer>(
        io_context, web_root.path(), [snapshot] { return snapshot; },
        [&requested_id](const std::uint64_t steam_id) {
            requested_id = steam_id;
            return true;
        });
    const std::uint16_t port = server->start(0U);
    std::jthread io_thread{[&] { io_context.run(); }};

    const std::string rejected = request(port, "/api/players/76561198000000001/kick", "POST");
    REQUIRE(rejected.starts_with("HTTP/1.1 403 Forbidden"));
    REQUIRE(requested_id == 0U);

    const std::string rebound_rejected =
        request(port, "/api/players/76561198000000001/kick", "POST",
                "Host: attacker.example\r\nX-Steam-Tunnel-Control: kick\r\n");
    REQUIRE(rebound_rejected.starts_with("HTTP/1.1 403 Forbidden"));
    REQUIRE(requested_id == 0U);

    const std::string accepted = request(port, "/api/players/76561198000000001/kick", "POST",
                                         "X-Steam-Tunnel-Control: kick\r\n");
    REQUIRE(accepted.starts_with("HTTP/1.1 202 Accepted"));
    REQUIRE(requested_id == 76561198000000001ULL);

    const std::string owner_rejected = request(port, "/api/players/76561198000000002/kick", "POST",
                                               "X-Steam-Tunnel-Control: kick\r\n");
    REQUIRE(owner_rejected.starts_with("HTTP/1.1 403 Forbidden"));

    server->stop();
    io_context.stop();
}

TEST_CASE("Status HTTP server prevents kick controls in Client mode") {
    asio::io_context io_context;
    const TemporaryWebRoot web_root;
    const auto snapshot = std::make_shared<steam_tunnel::StatusSnapshot>();
    snapshot->mode = "client";
    snapshot->lobby_id = 109775241234567890ULL;
    snapshot->players.push_back({
        .steam_id = 76561198000000001ULL,
        .nickname = "Host",
        .lobby_member = true,
        .host = true,
    });
    const auto server = std::make_shared<steam_tunnel::StatusHttpServer>(
        io_context, web_root.path(), [snapshot] { return snapshot; },
        [](const std::uint64_t) { return true; });
    const std::uint16_t port = server->start(0U);
    std::jthread io_thread{[&] { io_context.run(); }};

    const std::string client_rejected = request(port, "/api/players/76561198000000001/kick", "POST",
                                                "X-Steam-Tunnel-Control: kick\r\n");
    REQUIRE(client_rejected.starts_with("HTTP/1.1 403 Forbidden"));

    server->stop();
    io_context.stop();
}

TEST_CASE("Status HTTP server fails before binding when a web asset is missing") {
    asio::io_context io_context;
    const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path empty_root = std::filesystem::temp_directory_path() /
                                             ("steam-tunnel-empty-web-" + std::to_string(suffix));
    std::filesystem::create_directory(empty_root);
    const auto server = std::make_shared<steam_tunnel::StatusHttpServer>(
        io_context, empty_root, [] { return std::make_shared<steam_tunnel::StatusSnapshot>(); });

    REQUIRE_THROWS_AS(server->start(0U), steam_tunnel::StatusHttpServerError);
    REQUIRE_FALSE(server->running());

    std::error_code ignored;
    std::filesystem::remove_all(empty_root, ignored);
}
