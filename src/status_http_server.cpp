#include "steam_tunnel/status_http_server.hpp"
#include "steam_tunnel/session_nonce.hpp"

#include <asio/buffer.hpp>
#include <asio/dispatch.hpp>
#include <asio/error.hpp>
#include <asio/read.hpp>
#include <asio/read_until.hpp>
#include <asio/steady_timer.hpp>
#include <asio/streambuf.hpp>
#include <asio/write.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <istream>
#include <limits>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace steam_tunnel {
namespace {

constexpr std::size_t maximum_request_header_size = 8U * 1024U;
constexpr std::uintmax_t maximum_asset_size = 1024U * 1024U;
constexpr std::string_view kick_path_prefix = "/api/players/";
constexpr std::string_view kick_path_suffix = "/kick";
constexpr std::string_view control_header_name = "x-steam-tunnel-control";

std::shared_ptr<const std::string>
read_asset(const std::filesystem::path& web_root, const std::string_view filename,
           const std::uintmax_t size_limit = maximum_asset_size) {
    const std::filesystem::path path = web_root / filename;
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error) || error) {
        throw StatusHttpServerError("Status page asset is missing or unreadable: " + path.string());
    }
    const std::uintmax_t file_size = std::filesystem::file_size(path, error);
    if (error || file_size == 0U || file_size > size_limit) {
        throw StatusHttpServerError("Status page asset size is invalid: " + path.string());
    }

    std::ifstream input{path, std::ios::binary};
    if (!input) {
        throw StatusHttpServerError("Cannot open status page asset: " + path.string());
    }
    std::string contents(static_cast<std::size_t>(file_size), '\0');
    input.read(contents.data(), static_cast<std::streamsize>(contents.size()));
    if (!input || input.gcount() != static_cast<std::streamsize>(contents.size())) {
        throw StatusHttpServerError("Cannot read status page asset: " + path.string());
    }
    return std::make_shared<const std::string>(std::move(contents));
}

std::string make_response(const int status, const std::string_view reason,
                          const std::string_view content_type, const std::string_view body) {
    std::ostringstream response;
    response << "HTTP/1.1 " << status << ' ' << reason << "\r\n"
             << "Content-Type: " << content_type << "\r\n"
             << "Content-Length: " << body.size() << "\r\n"
             << "Cache-Control: no-store\r\n"
             << "Connection: close\r\n"
             << "X-Content-Type-Options: nosniff\r\n"
             << "X-Frame-Options: DENY\r\n"
             << "Referrer-Policy: no-referrer\r\n"
             << "Content-Security-Policy: default-src 'none'; script-src 'self'; "
                "style-src 'self'; img-src 'self' blob:; font-src 'self'; connect-src 'self'; base-uri "
                "'none'; frame-ancestors 'none'\r\n\r\n"
             << body;
    return response.str();
}

std::string lowercase_ascii(std::string value) {
    std::ranges::transform(value, value.begin(), [](const unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

std::string_view trim_ascii_whitespace(std::string_view value) {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) {
        value.remove_prefix(1U);
    }
    while (!value.empty() &&
           (value.back() == ' ' || value.back() == '\t' || value.back() == '\r')) {
        value.remove_suffix(1U);
    }
    return value;
}

struct RequestHeaders {
    bool kick_control{};
    bool loopback_host{};
    bool valid{true};
    std::size_t content_length{};
    std::string origin;
    std::string token;
    std::string content_type;
};

RequestHeaders parse_request_headers(std::istream& request, const std::uint16_t port) {
    RequestHeaders result;
    std::size_t host_header_count{};
    std::size_t length_count{}, origin_count{}, token_count{};
    std::string line;
    while (std::getline(request, line)) {
        if (line == "\r" || line.empty()) {
            break;
        }
        const std::size_t separator = line.find(':');
        if (separator == std::string::npos) {
            result.valid = false;
            continue;
        }
        const std::string name = lowercase_ascii(line.substr(0U, separator));
        const std::string_view value =
            trim_ascii_whitespace(std::string_view{line}.substr(separator + 1U));
        if (name == control_header_name && value == "kick") {
            result.kick_control = true;
        }
        if (name == "host") {
            ++host_header_count;
            result.loopback_host =
                host_header_count == 1U &&
                (value == "127.0.0.1" || value == "127.0.0.1:" + std::to_string(port));
        }
        if (name == "content-length") {
            const auto [end, error] =
                std::from_chars(value.data(), value.data() + value.size(), result.content_length);
            if (++length_count != 1U || error != std::errc{} || end != value.data() + value.size())
                result.valid = false;
        }
        if (name == "transfer-encoding")
            result.valid = false;
        if (name == "origin") {
            result.origin = value;
            if (++origin_count != 1U)
                result.valid = false;
        }
        if (name == "x-steam-tunnel-token") {
            result.token = value;
            if (++token_count != 1U)
                result.valid = false;
        }
        if (name == "content-type")
            result.content_type = value;
    }
    return result;
}

std::optional<std::uint64_t> parse_kick_target(const std::string_view target) {
    if (target.size() <= kick_path_prefix.size() + kick_path_suffix.size() ||
        !target.starts_with(kick_path_prefix) || !target.ends_with(kick_path_suffix)) {
        return std::nullopt;
    }
    const std::string_view id_text = target.substr(
        kick_path_prefix.size(), target.size() - kick_path_prefix.size() - kick_path_suffix.size());
    if (id_text.empty()) {
        return std::nullopt;
    }
    std::uint64_t steam_id{};
    const auto [end, error] =
        std::from_chars(id_text.data(), id_text.data() + id_text.size(), steam_id);
    if (error != std::errc{} || end != id_text.data() + id_text.size() || steam_id == 0U) {
        return std::nullopt;
    }
    return steam_id;
}

constexpr std::string_view friend_avatar_prefix = "/api/friends/avatar/";

// Steam's small avatar has fixed dimensions. A 24-bit BMP keeps encoding local and dependency-free.
std::string encode_friend_avatar(const FriendAvatar& pixels) {
    constexpr std::size_t header_size = 54;
    constexpr std::size_t row_size = friend_avatar_size * 3;
    static_assert(row_size % 4 == 0);
    std::string image(header_size + row_size * friend_avatar_size, '\0');
    const auto write = [&image](const std::size_t offset, const std::uint32_t value,
                                const std::size_t length) {
        for (std::size_t index = 0; index < length; ++index)
            image[offset + index] = static_cast<char>((value >> (index * 8U)) & 0xffU);
    };
    image[0] = 'B';
    image[1] = 'M';
    write(2, static_cast<std::uint32_t>(image.size()), 4);
    write(10, header_size, 4);
    write(14, 40, 4);
    write(18, friend_avatar_size, 4);
    write(22, friend_avatar_size, 4);
    write(26, 1, 2);
    write(28, 24, 2);
    write(34, row_size * friend_avatar_size, 4);
    for (std::size_t y = 0; y < friend_avatar_size; ++y) {
        const auto row = header_size + (friend_avatar_size - y - 1) * row_size;
        for (std::size_t x = 0; x < friend_avatar_size; ++x) {
            const auto rgba = (y * friend_avatar_size + x) * 4;
            const auto bgr = row + x * 3;
            image[bgr] = static_cast<char>(pixels[rgba + 2]);
            image[bgr + 1] = static_cast<char>(pixels[rgba + 1]);
            image[bgr + 2] = static_cast<char>(pixels[rgba]);
        }
    }
    return image;
}

class HttpSession final : public std::enable_shared_from_this<HttpSession> {
  public:
    HttpSession(asio::ip::tcp::socket socket, StatusHttpServer::SnapshotProvider provider,
                StatusHttpServer::KickHandler kick, StatusHttpServer::ControlHandler control,
                StatusHttpServer::LogProvider logs, StatusHttpServer::FriendProvider friends,
                std::string token, std::filesystem::path root,
                std::shared_ptr<const std::string> html, std::shared_ptr<const std::string> css,
                std::shared_ptr<const std::string> js)
        : socket_{std::move(socket)}, timer_{socket_.get_executor()},
          request_buffer_{maximum_request_header_size + maximum_body_size},
          snapshot_provider_{std::move(provider)}, kick_handler_{std::move(kick)},
          control_handler_{std::move(control)}, log_provider_{std::move(logs)},
          friend_provider_{std::move(friends)},
          token_{std::move(token)}, web_root_{std::move(root)}, index_html_{std::move(html)},
          styles_css_{std::move(css)}, app_js_{std::move(js)} {}

    void start() {
        const auto self = shared_from_this();
        timer_.expires_after(std::chrono::seconds{5});
        timer_.async_wait([self](const std::error_code& error) {
            if (!error) {
                std::error_code ignored;
                self->socket_.close(ignored);
            }
        });
        asio::async_read_until(socket_, request_buffer_, "\r\n\r\n",
                               [self](const std::error_code& error, const std::size_t header_size) {
                                   if (error) {
                                       self->close();
                                       return;
                                   }
                                   if (header_size > maximum_request_header_size) {
                                       self->reject(413, "request_too_large");
                                       return;
                                   }
                                   self->read_headers();
                               });
    }

  private:
    static constexpr std::size_t maximum_body_size = 32768U;

    void close() {
        std::error_code ignored;
        timer_.cancel(ignored);
        socket_.close(ignored);
    }

    void reject(const int status, const std::string_view code) {
        const auto reason = status == 400   ? "Bad Request"
                            : status == 403 ? "Forbidden"
                            : status == 404 ? "Not Found"
                            : status == 405 ? "Method Not Allowed"
                            : status == 413 ? "Payload Too Large"
                                            : "Service Unavailable";
        send(make_response(status, reason, "application/json; charset=utf-8",
                           nlohmann::json{{"error", code}}.dump()));
    }

    void read_headers() {
        std::istream input{&request_buffer_};
        std::string version, trailing, line;
        std::getline(input, line);
        std::istringstream first{line};
        first >> method_ >> target_ >> version;
        if (method_.empty() || target_.empty() || (first >> trailing) ||
            (version != "HTTP/1.1" && version != "HTTP/1.0")) {
            reject(400, "invalid_request");
            return;
        }
        headers_ = parse_request_headers(input, socket_.local_endpoint().port());
        if (!headers_.valid) {
            reject(400, "invalid_headers");
            return;
        }
        if (!headers_.loopback_host) {
            reject(403, "invalid_host");
            return;
        }
        if (headers_.content_length > maximum_body_size) {
            reject(413, "request_too_large");
            return;
        }
        if (target_ == "/api/logs" || target_.starts_with("/api/logs?") ||
            target_ == "/api/friends" || target_.starts_with(friend_avatar_prefix)) {
            const auto origin =
                "http://127.0.0.1:" + std::to_string(socket_.local_endpoint().port());
            if (token_.empty() || headers_.token != token_ ||
                (!headers_.origin.empty() && headers_.origin != origin)) {
                reject(403, "invalid_control_token");
                return;
            }
        }
        if (method_ == "POST" && target_ == "/api/commands") {
            const auto origin =
                "http://127.0.0.1:" + std::to_string(socket_.local_endpoint().port());
            if (headers_.origin != origin || token_.empty() || headers_.token != token_) {
                reject(403, "invalid_control_token");
                return;
            }
            if (headers_.content_type != "application/json" || headers_.content_length == 0U) {
                reject(400, "json_required");
                return;
            }
        }
        if (request_buffer_.size() < headers_.content_length) {
            const auto self = shared_from_this();
            asio::async_read(
                socket_, request_buffer_,
                asio::transfer_exactly(headers_.content_length - request_buffer_.size()),
                [self](const std::error_code& error, std::size_t) {
                    if (error)
                        self->close();
                    else
                        self->handle_request();
                });
        } else
            handle_request();
    }

    void handle_request() {
        if (method_ == "POST") {
            handle_post();
            return;
        }
        if (method_ != "GET") {
            reject(405, "method_not_allowed");
            return;
        }
        if (target_ == "/api/friends" || target_.starts_with(friend_avatar_prefix)) {
            handle_friends();
            return;
        }
        if (target_ == "/api/logs" || target_.starts_with("/api/logs?")) {
            if (!log_provider_) {
                reject(503, "log_unavailable");
                return;
            }
            constexpr std::string_view prefix = "/api/logs?cursor=";
            if (target_ != "/api/logs" && !target_.starts_with(prefix)) {
                reject(400, "invalid_log_cursor");
                return;
            }
            try {
                std::string cursor =
                    target_ == "/api/logs" ? std::string{} : target_.substr(prefix.size());
                for (std::size_t position = 0; position < cursor.size(); ++position) {
                    if (cursor[position] != '%')
                        continue;
                    unsigned byte{};
                    if (position + 2 >= cursor.size())
                        throw LogError("invalid_log_cursor");
                    const auto [end, error] = std::from_chars(
                        cursor.data() + position + 1, cursor.data() + position + 3, byte, 16);
                    if (error != std::errc{} || end != cursor.data() + position + 3)
                        throw LogError("invalid_log_cursor");
                    cursor.replace(position, 3, 1, static_cast<char>(byte));
                }
                const auto chunk = log_provider_(cursor);
                const nlohmann::json document{{"filename", chunk.filename},
                                              {"text", chunk.text},
                                              {"next_cursor", chunk.next_cursor},
                                              {"reset", chunk.reset},
                                              {"truncated", chunk.truncated}};
                asset("application/json",
                      document.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
            } catch (const LogError& error) {
                reject(std::string_view{error.what()} == "invalid_log_cursor" ? 400 : 503,
                       error.what());
            } catch (const std::exception&) {
                reject(503, "log_read_failed");
            }
            return;
        }
        if (target_ == "/" || target_ == "/index.html") {
            asset("text/html", *index_html_);
            return;
        }
        if (target_ == "/styles.css") {
            asset("text/css", *styles_css_);
            return;
        }
        if (target_ == "/app.js") {
            asset("text/javascript", *app_js_);
            return;
        }
        if (target_ == "/assets/logo.png") {
            try {
                asset("image/png", *read_asset(web_root_, "assets/logo.png", 4U * 1024U * 1024U));
            } catch (const StatusHttpServerError&) {
                reject(404, "not_found");
            }
            return;
        }
        if (target_ == "/flags/en.svg" || target_ == "/flags/ru.svg" ||
            target_ == "/flags/uk.svg" || target_ == "/assets/copy.svg" ||
            target_ == "/assets/check.svg" || target_ == "/assets/friends.svg" ||
            target_ == "/assets/invite.svg" || target_ == "/assets/power.svg") {
            try {
                asset("image/svg+xml", *read_asset(web_root_, std::string_view{target_}.substr(1)));
            } catch (const StatusHttpServerError&) {
                reject(404, "not_found");
            }
            return;
        }
        if (target_ != "/api/status" && target_ != "/api/bootstrap" && target_ != "/api/config" &&
            target_ != "/api/relays") {
            reject(404, "not_found");
            return;
        }
        const auto snapshot = snapshot_provider_();
        if (!snapshot) {
            reject(503, "status_unavailable");
            return;
        }
        auto document = nlohmann::json::parse(serialize_status_snapshot(*snapshot));
        if (target_ == "/api/bootstrap")
            document["control_token"] = token_;
        if (target_ == "/api/config")
            document = {{"config", document["config"]}, {"revision", snapshot->config_revision}};
        if (target_ == "/api/relays")
            document = {{"relays", document["relays"]}, {"measuring", snapshot->relay_measuring}};
        asset("application/json", document.dump());
    }

    void handle_friends() {
        const auto roster = friend_provider_ ? friend_provider_() : nullptr;
        const auto status = snapshot_provider_();
        if (!roster || !status || status->mode != "host" || status->phase != "lobby" ||
            roster->lobby_id == 0 || roster->lobby_id != status->lobby_id) {
            reject(404, "friends_unavailable");
            return;
        }
        if (target_ == "/api/friends") {
            auto friends = nlohmann::json::array();
            const auto now = InviteClock::now();
            for (const auto& entry : roster->friends) {
                const auto cooldown = entry.invite_again_at > now
                                          ? std::chrono::ceil<std::chrono::milliseconds>(
                                                entry.invite_again_at - now).count()
                                          : 0;
                friends.push_back({
                    {"steam_id", std::to_string(entry.steam_id)}, {"nickname", entry.nickname},
                    {"online", entry.online}, {"avatar", static_cast<bool>(entry.avatar)},
                    {"cooldown_ms", cooldown},
                });
            }
            const nlohmann::json doc{{"lobby_id", std::to_string(roster->lobby_id)},
                                    {"friends", std::move(friends)}};
            asset("application/json", doc.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
            return;
        }
        const auto id = std::string_view{target_}.substr(friend_avatar_prefix.size());
        std::uint64_t steam_id{};
        const auto [end, error] = std::from_chars(id.data(), id.data() + id.size(), steam_id);
        if (error != std::errc{} || end != id.data() + id.size() || steam_id == 0) {
            reject(404, "not_found");
            return;
        }
        const auto entry = std::ranges::find(roster->friends, steam_id, &SteamFriend::steam_id);
        if (entry == roster->friends.end() || !entry->avatar) {
            reject(404, "not_found");
            return;
        }
        send(make_response(200, "OK", "image/bmp", encode_friend_avatar(*entry->avatar)));
    }

    void handle_post() {
        if (target_ == "/api/commands") {
            std::string body(headers_.content_length, '\0');
            std::istream input{&request_buffer_};
            input.read(body.data(), static_cast<std::streamsize>(body.size()));
            try {
                auto command = parse_control_command(body);
                const auto id = command.id;
                if (!control_handler_ || !control_handler_(std::move(command))) {
                    reject(503, "queue_full");
                    return;
                }
                send(make_response(202, "Accepted", "application/json; charset=utf-8",
                                   nlohmann::json{{"id", id}, {"status", "accepted"}}.dump()));
            } catch (const ConfigError& error) {
                send(make_response(
                    400, "Bad Request", "application/json; charset=utf-8",
                    nlohmann::json{{"error", "invalid_settings"}, {"detail", error.what()}}
                        .dump()));
            }
            return;
        }
        const auto id = parse_kick_target(target_);
        if (!id) {
            reject(404, "not_found");
            return;
        }
        if (!headers_.kick_control ||
            (!headers_.origin.empty() &&
             headers_.origin !=
                 "http://127.0.0.1:" + std::to_string(socket_.local_endpoint().port()))) {
            reject(403, "local_control_required");
            return;
        }
        const auto snapshot = snapshot_provider_();
        if (!snapshot) {
            reject(503, "status_unavailable");
            return;
        }
        if (snapshot->mode != "host" || snapshot->lobby_id == 0U) {
            reject(403, "host_only");
            return;
        }
        const auto player = std::ranges::find_if(snapshot->players,
                                                 [id](const auto& p) { return p.steam_id == *id; });
        if (player == snapshot->players.end()) {
            reject(404, "player_not_found");
            return;
        }
        if (player->host || !player->lobby_member ||
            player->connection_state == PlayerConnectionState::kicked) {
            reject(403, "player_cannot_be_kicked");
            return;
        }
        if (!kick_handler_ || !kick_handler_(*id)) {
            reject(503, "queue_full");
            return;
        }
        send(make_response(202, "Accepted", "application/json; charset=utf-8",
                           R"({"status":"accepted"})"));
    }

    void asset(const std::string_view type, const std::string_view body) {
        send(make_response(200, "OK", std::string{type} + "; charset=utf-8", body));
    }

    void send(std::string response) {
        const auto owned = std::make_shared<std::string>(std::move(response));
        const auto self = shared_from_this();
        asio::async_write(socket_, asio::buffer(*owned),
                          [self, owned](const std::error_code&, std::size_t) { self->close(); });
    }

    asio::ip::tcp::socket socket_;
    asio::steady_timer timer_;
    asio::streambuf request_buffer_;
    StatusHttpServer::SnapshotProvider snapshot_provider_;
    StatusHttpServer::KickHandler kick_handler_;
    StatusHttpServer::ControlHandler control_handler_;
    StatusHttpServer::LogProvider log_provider_;
    StatusHttpServer::FriendProvider friend_provider_;
    std::string token_;
    std::filesystem::path web_root_;
    std::shared_ptr<const std::string> index_html_, styles_css_, app_js_;
    RequestHeaders headers_;
    std::string method_, target_;
};
} // namespace

StatusHttpServer::StatusHttpServer(asio::io_context& io_context, std::filesystem::path web_root,
                                   SnapshotProvider snapshot_provider, KickHandler kick_handler,
                                   ControlHandler control_handler, LogProvider log_provider,
                                   FriendProvider friend_provider)
    : strand_{asio::make_strand(io_context)}, acceptor_{strand_}, web_root_{std::move(web_root)},
      snapshot_provider_{std::move(snapshot_provider)}, kick_handler_{std::move(kick_handler)},
      control_handler_{std::move(control_handler)}, log_provider_{std::move(log_provider)},
      friend_provider_{std::move(friend_provider)},
      control_token_{encode_session_nonce(generate_session_nonce())} {
    if (web_root_.empty()) {
        throw std::invalid_argument("Status HTTP server requires a web asset directory");
    }
    if (!snapshot_provider_) {
        throw std::invalid_argument("Status HTTP server requires a snapshot provider");
    }
}

std::uint16_t StatusHttpServer::start(const std::uint16_t port) {
    if (running_) {
        throw StatusHttpServerError("Status HTTP server is already running");
    }

    index_html_ = read_asset(web_root_, "index.html");
    styles_css_ = read_asset(web_root_, "styles.css");
    app_js_ = read_asset(web_root_, "app.js");

    std::error_code error;
    acceptor_.open(asio::ip::tcp::v4(), error);
    if (!error) {
        acceptor_.set_option(asio::socket_base::reuse_address(false), error);
    }
    if (!error) {
        acceptor_.bind(asio::ip::tcp::endpoint{asio::ip::address_v4::loopback(), port}, error);
    }
    if (!error) {
        acceptor_.listen(asio::socket_base::max_listen_connections, error);
    }
    if (error) {
        std::error_code ignored;
        acceptor_.close(ignored);
        throw StatusHttpServerError("Cannot start the local status HTTP server: " +
                                    error.message());
    }

    selected_port_ = acceptor_.local_endpoint().port();
    running_ = true;
    accept_next();
    return selected_port_;
}

void StatusHttpServer::stop() noexcept {
    running_ = false;
    const std::weak_ptr<StatusHttpServer> weak = weak_from_this();
    asio::dispatch(strand_, [weak] {
        if (const std::shared_ptr<StatusHttpServer> self = weak.lock()) {
            std::error_code ignored;
            self->acceptor_.cancel(ignored);
            self->acceptor_.close(ignored);
            self->selected_port_ = 0U;
        }
    });
}

std::uint16_t StatusHttpServer::port() const noexcept { return selected_port_; }

bool StatusHttpServer::running() const noexcept { return running_; }

void StatusHttpServer::accept_next() {
    if (!running_) {
        return;
    }
    const std::shared_ptr<StatusHttpServer> self = shared_from_this();
    acceptor_.async_accept([self](const std::error_code& error, asio::ip::tcp::socket socket) {
        if (!self->running_) {
            return;
        }
        if (!error) {
            std::make_shared<HttpSession>(
                std::move(socket), self->snapshot_provider_, self->kick_handler_,
                self->control_handler_, self->log_provider_, self->friend_provider_,
                self->control_token_, self->web_root_,
                self->index_html_, self->styles_css_, self->app_js_)
                ->start();
        }
        if (error != asio::error::operation_aborted) {
            self->accept_next();
        }
    });
}

} // namespace steam_tunnel
