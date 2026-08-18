#include "steam_tunnel/status_http_server.hpp"

#include <asio/bind_executor.hpp>
#include <asio/buffer.hpp>
#include <asio/dispatch.hpp>
#include <asio/error.hpp>
#include <asio/read_until.hpp>
#include <asio/streambuf.hpp>
#include <asio/write.hpp>

#include <cstddef>
#include <istream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace steam_tunnel {
namespace {

constexpr std::size_t maximum_request_header_size = 8U * 1024U;

constexpr std::string_view status_page = R"HTML(<!doctype html>
<html lang="ru">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Steam P2P Tunnel — статус</title>
<style>
:root{color-scheme:dark;font-family:Inter,Segoe UI,sans-serif;background:#0a0f1c;color:#e7edf8}
*{box-sizing:border-box}body{margin:0;min-height:100vh;background:radial-gradient(circle at 15% 0,#18335b 0,transparent 38%),#0a0f1c}
main{width:min(1180px,calc(100% - 32px));margin:0 auto;padding:32px 0 48px}
header,.panel{background:#10192acc;border:1px solid #253551;border-radius:16px;box-shadow:0 18px 55px #0007}
header{display:flex;gap:24px;align-items:center;justify-content:space-between;padding:24px;margin-bottom:20px}
h1{font-size:clamp(22px,4vw,34px);margin:0 0 7px}.muted{color:#91a2bd}.live{display:flex;align-items:center;gap:9px;white-space:nowrap}
.dot{width:11px;height:11px;border-radius:50%;background:#41d17d;box-shadow:0 0 15px #41d17d}.dot.error{background:#ff6262;box-shadow:0 0 15px #ff6262}
.summary{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:14px;margin-bottom:20px}.card{padding:18px;background:#10192acc;border:1px solid #253551;border-radius:14px}
.label{font-size:12px;text-transform:uppercase;letter-spacing:.09em;color:#8295b1}.value{font-size:20px;font-weight:700;margin-top:7px;overflow-wrap:anywhere}
.panel{overflow:hidden}.panel-title{padding:19px 22px;border-bottom:1px solid #253551;font-weight:700}
table{width:100%;border-collapse:collapse}th,td{text-align:left;padding:14px 16px;border-bottom:1px solid #1d2a41}th{font-size:12px;color:#8295b1;text-transform:uppercase;letter-spacing:.06em}
tbody tr:last-child td{border-bottom:0}.name{font-weight:700}.steamid{font:12px Consolas,monospace;color:#91a2bd;margin-top:4px}.badge{display:inline-block;padding:4px 9px;border-radius:999px;background:#263651;color:#c7d5e9;font-size:12px}
.badge.active{background:#174b34;color:#75efa8}.badge.connecting{background:#514117;color:#ffd568}.ping{font-weight:700}.empty{padding:34px;text-align:center;color:#91a2bd}.error-text{color:#ff8585}
@media(max-width:800px){.summary{grid-template-columns:repeat(2,minmax(0,1fr))}header{align-items:flex-start;flex-direction:column}.panel{overflow-x:auto}table{min-width:760px}}
@media(max-width:480px){main{width:min(100% - 20px,1180px);padding-top:10px}.summary{grid-template-columns:1fr}header{padding:18px}}
</style>
</head>
<body>
<main>
<header><div><h1>Steam P2P Tunnel</h1><div class="muted">Локальная диагностика соединений</div></div><div class="live"><span id="dot" class="dot"></span><span id="health">Обновление…</span></div></header>
<section class="summary">
<div class="card"><div class="label">Режим</div><div id="mode" class="value">—</div></div>
<div class="card"><div class="label">Тип туннеля</div><div id="tunnel" class="value">—</div></div>
<div class="card"><div class="label">Lobby ID</div><div id="lobby" class="value">—</div></div>
<div class="card"><div class="label">Состояние</div><div id="session" class="value">—</div></div>
</section>
<section class="panel"><div class="panel-title">Игроки</div><table><thead><tr><th>Игрок</th><th>Роль</th><th>Соединение</th><th>Ping</th><th>Качество</th><th>Трафик</th><th>Очередь</th></tr></thead><tbody id="players"></tbody></table><div id="empty" class="empty" hidden>Участники ещё не подключились</div></section>
</main>
<script>
const byId=id=>document.getElementById(id);
const text=(node,value)=>{node.textContent=value};
const bytes=value=>{if(value<1024)return value+' B';if(value<1048576)return (value/1024).toFixed(1)+' KiB';return (value/1048576).toFixed(1)+' MiB'};
const quality=value=>value==null?'—':Math.round(value*100)+'%';
const stateLabel={lobby_only:'В Lobby',connecting:'Подключение',connected:'Подключён',active:'Активен',disconnected:'Отключён'};
function cell(row,value,className){const td=document.createElement('td');if(className)td.className=className;text(td,value);row.append(td);return td}
function renderPlayer(player){const row=document.createElement('tr');const identity=document.createElement('td');const name=document.createElement('div');name.className='name';text(name,player.nickname||'unknown');const id=document.createElement('div');id.className='steamid';text(id,player.steam_id);identity.append(name,id);row.append(identity);cell(row,player.host?'Host':'Client');const state=cell(row,'');const badge=document.createElement('span');badge.className='badge '+player.connection_state;text(badge,stateLabel[player.connection_state]||player.connection_state);state.append(badge);cell(row,player.ping_ms==null?'—':player.ping_ms+' ms','ping');cell(row,quality(player.local_connection_quality));cell(row,bytes(player.bytes_sent)+' / '+bytes(player.bytes_received));cell(row,player.pending_reliable_bytes==null?'—':bytes(player.pending_reliable_bytes));return row}
function render(data){text(byId('mode'),data.application.mode);text(byId('tunnel'),data.application.tunnel_type.toUpperCase());text(byId('lobby'),data.lobby.id==='0'?'—':data.lobby.id);text(byId('session'),data.lobby.session_status);const body=byId('players');body.replaceChildren(...data.players.map(renderPlayer));byId('empty').hidden=data.players.length!==0;text(byId('health'),'Обновлено '+new Date(data.generated_at_unix_ms).toLocaleTimeString());byId('health').className='';byId('dot').classList.remove('error')}
async function refresh(){try{const response=await fetch('/api/status',{cache:'no-store'});if(!response.ok)throw new Error('HTTP '+response.status);render(await response.json())}catch(error){text(byId('health'),'Нет данных');byId('health').className='error-text';byId('dot').classList.add('error')}}
refresh();setInterval(refresh,1000);
</script>
</body>
</html>)HTML";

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
             << "Content-Security-Policy: default-src 'self'; script-src 'unsafe-inline'; "
                "style-src 'unsafe-inline'; connect-src 'self'; base-uri 'none'; "
                "frame-ancestors 'none'\r\n\r\n"
             << body;
    return response.str();
}

class HttpSession final : public std::enable_shared_from_this<HttpSession> {
  public:
    HttpSession(asio::ip::tcp::socket socket, StatusHttpServer::SnapshotProvider snapshot_provider)
        : socket_{std::move(socket)}, request_buffer_{maximum_request_header_size},
          snapshot_provider_{std::move(snapshot_provider)} {}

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

        if (method.empty() || target.empty() || (version != "HTTP/1.0" && version != "HTTP/1.1")) {
            send(make_response(400, "Bad Request", "application/json; charset=utf-8",
                               R"({"error":"invalid request"})"));
            return;
        }
        if (method != "GET") {
            send(make_response(405, "Method Not Allowed", "application/json; charset=utf-8",
                               R"({"error":"method not allowed"})"));
            return;
        }
        if (target == "/" || target == "/index.html") {
            send(make_response(200, "OK", "text/html; charset=utf-8", status_page));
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
};

} // namespace

StatusHttpServer::StatusHttpServer(asio::io_context& io_context, SnapshotProvider snapshot_provider)
    : strand_{asio::make_strand(io_context)}, acceptor_{strand_},
      snapshot_provider_{std::move(snapshot_provider)} {
    if (!snapshot_provider_) {
        throw std::invalid_argument("Status HTTP server requires a snapshot provider");
    }
}

std::uint16_t StatusHttpServer::start(const std::uint16_t port) {
    if (running_) {
        throw StatusHttpServerError("Status HTTP server is already running");
    }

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
            std::make_shared<HttpSession>(std::move(socket), self->snapshot_provider_)->start();
        }
        if (error != asio::error::operation_aborted) {
            self->accept_next();
        }
    });
}

} // namespace steam_tunnel
