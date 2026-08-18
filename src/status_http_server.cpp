#include "steam_tunnel/status_http_server.hpp"

#include <asio/buffer.hpp>
#include <asio/dispatch.hpp>
#include <asio/error.hpp>
#include <asio/read_until.hpp>
#include <asio/streambuf.hpp>
#include <asio/write.hpp>

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <istream>
#include <limits>
#include <memory>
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

std::shared_ptr<const std::string> read_asset(const std::filesystem::path& web_root,
                                              const std::string_view filename) {
    const std::filesystem::path path = web_root / filename;
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error) || error) {
        throw StatusHttpServerError("Status page asset is missing or unreadable: " + path.string());
    }
    const std::uintmax_t file_size = std::filesystem::file_size(path, error);
    if (error || file_size == 0U || file_size > maximum_asset_size) {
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
    response
        << "HTTP/1.1 " << status << ' ' << reason << "\r\n"
        << "Content-Type: " << content_type << "\r\n"
        << "Content-Length: " << body.size() << "\r\n"
        << "Cache-Control: no-store\r\n"
        << "Connection: close\r\n"
        << "X-Content-Type-Options: nosniff\r\n"
        << "X-Frame-Options: DENY\r\n"
        << "Referrer-Policy: no-referrer\r\n"
        << "Content-Security-Policy: default-src 'none'; script-src 'self'; "
           "style-src 'self'; connect-src 'self'; base-uri 'none'; frame-ancestors 'none'\r\n\r\n"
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
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t' ||
                              value.back() == '\r')) {
        value.remove_suffix(1U);
    }
    return value;
}

struct RequestHeaders {
    bool kick_control{};
    bool loopback_host{};
};

RequestHeaders parse_request_headers(std::istream& request) {
    RequestHeaders result;
    std::size_t host_header_count{};
    std::string line;
    while (std::getline(request, line)) {
        if (line == "\r" || line.empty()) {
            break;
        }
        const std::size_t separator = line.find(':');
        if (separator == std::string::npos) {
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
                (value == "127.0.0.1" || value.starts_with("127.0.0.1:"));
        }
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

class HttpSession final : public std::enable_shared_from_this<HttpSession> {
  public:
    HttpSession(asio::ip::tcp::socket socket, StatusHttpServer::SnapshotProvider snapshot_provider,
                StatusHttpServer::KickHandler kick_handler,
                std::shared_ptr<const std::string> index_html,
                std::shared_ptr<const std::string> styles_css,
                std::shared_ptr<const std::string> app_js)
        : socket_{std::move(socket)}, request_buffer_{maximum_request_header_size},
          snapshot_provider_{std::move(snapshot_provider)}, kick_handler_{std::move(kick_handler)},
          index_html_{std::move(index_html)}, styles_css_{std::move(styles_css)},
          app_js_{std::move(app_js)} {}

    void start() {
        const std::shared_ptr<HttpSession> self = shared_from_this();
        asio::async_read_until(socket_, request_buffer_, "\r\n\r\n",
                               [self](const std::error_code& error, std::size_t) {
                                   if (!error) {
                                       self->handle_request();
                                   }
                               });
    }

  private:
    void handle_request() {
        std::istream request{&request_buffer_};
        std::string method;
        std::string target;
        std::string version;
        request >> method >> target >> version;
        request.ignore(std::numeric_limits<std::streamsize>::max(), '\n');

        if (method.empty() || target.empty() || (version != "HTTP/1.0" && version != "HTTP/1.1")) {
            send(make_response(400, "Bad Request", "application/json; charset=utf-8",
                               R"({"error":"invalid request"})"));
            return;
        }
        if (method == "POST") {
            handle_post(target, parse_request_headers(request));
            return;
        }
        if (method != "GET") {
            send(make_response(405, "Method Not Allowed", "application/json; charset=utf-8",
                               R"({"error":"method not allowed"})"));
            return;
        }
        if (target == "/" || target == "/index.html") {
            send(make_response(200, "OK", "text/html; charset=utf-8", *index_html_));
            return;
        }
        if (target == "/styles.css") {
            send(make_response(200, "OK", "text/css; charset=utf-8", *styles_css_));
            return;
        }
        if (target == "/app.js") {
            send(make_response(200, "OK", "text/javascript; charset=utf-8", *app_js_));
            return;
        }
        if (target == "/api/status") {
            const std::shared_ptr<const StatusSnapshot> snapshot = snapshot_provider_();
            if (!snapshot) {
                send(make_response(503, "Service Unavailable", "application/json; charset=utf-8",
                                   R"({"error":"status unavailable"})"));
                return;
            }
            send(make_response(200, "OK", "application/json; charset=utf-8",
                               serialize_status_snapshot(*snapshot)));
            return;
        }
        send(make_response(404, "Not Found", "application/json; charset=utf-8",
                           R"({"error":"not found"})"));
    }

    void handle_post(const std::string_view target, const RequestHeaders& headers) {
        const std::optional<std::uint64_t> steam_id = parse_kick_target(target);
        if (!steam_id) {
            send(make_response(404, "Not Found", "application/json; charset=utf-8",
                               R"({"error":"not found"})"));
            return;
        }
        if (!headers.kick_control || !headers.loopback_host) {
            send(make_response(403, "Forbidden", "application/json; charset=utf-8",
                               R"({"error":"local control headers required"})"));
            return;
        }

        const std::shared_ptr<const StatusSnapshot> snapshot = snapshot_provider_();
        if (!snapshot) {
            send(make_response(503, "Service Unavailable", "application/json; charset=utf-8",
                               R"({"error":"status unavailable"})"));
            return;
        }
        if (snapshot->mode != "host" || snapshot->lobby_id == 0U) {
            send(make_response(403, "Forbidden", "application/json; charset=utf-8",
                               R"({"error":"host control only"})"));
            return;
        }
        const auto player = std::ranges::find_if(snapshot->players, [steam_id](const auto& item) {
            return item.steam_id == *steam_id;
        });
        if (player == snapshot->players.end()) {
            send(make_response(404, "Not Found", "application/json; charset=utf-8",
                               R"({"error":"player not found"})"));
            return;
        }
        if (player->host || !player->lobby_member ||
            player->connection_state == PlayerConnectionState::kicked) {
            send(make_response(403, "Forbidden", "application/json; charset=utf-8",
                               R"({"error":"player cannot be kicked"})"));
            return;
        }
        if (!kick_handler_ || !kick_handler_(*steam_id)) {
            send(make_response(503, "Service Unavailable", "application/json; charset=utf-8",
                               R"({"error":"control queue unavailable"})"));
            return;
        }
        send(make_response(202, "Accepted", "application/json; charset=utf-8",
                           R"({"status":"accepted"})"));
    }

    void send(std::string response) {
        const std::shared_ptr<std::string> owned =
            std::make_shared<std::string>(std::move(response));
        const std::shared_ptr<HttpSession> self = shared_from_this();
        asio::async_write(socket_, asio::buffer(*owned),
                          [self, owned](const std::error_code&, std::size_t) {
                              std::error_code ignored;
                              self->socket_.shutdown(asio::ip::tcp::socket::shutdown_both, ignored);
                              self->socket_.close(ignored);
                          });
    }

    asio::ip::tcp::socket socket_;
    asio::streambuf request_buffer_;
    StatusHttpServer::SnapshotProvider snapshot_provider_;
    StatusHttpServer::KickHandler kick_handler_;
    std::shared_ptr<const std::string> index_html_;
    std::shared_ptr<const std::string> styles_css_;
    std::shared_ptr<const std::string> app_js_;
};

} // namespace

StatusHttpServer::StatusHttpServer(asio::io_context& io_context, std::filesystem::path web_root,
                                   SnapshotProvider snapshot_provider, KickHandler kick_handler)
    : strand_{asio::make_strand(io_context)}, acceptor_{strand_}, web_root_{std::move(web_root)},
      snapshot_provider_{std::move(snapshot_provider)}, kick_handler_{std::move(kick_handler)} {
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
            std::make_shared<HttpSession>(std::move(socket), self->snapshot_provider_,
                                          self->kick_handler_, self->index_html_, self->styles_css_,
                                          self->app_js_)
                ->start();
        }
        if (error != asio::error::operation_aborted) {
            self->accept_next();
        }
    });
}

} // namespace steam_tunnel
