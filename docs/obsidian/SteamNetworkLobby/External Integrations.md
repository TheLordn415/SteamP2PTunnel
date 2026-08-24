---
title: External Integrations
type: reference
status: active
tags: [project/steam-network-lobby, documentation/integrations]
---

# External Integrations

## Steam Client and Steamworks

```text
Application → SteamRuntime → SteamAPI / Steam user identity / invitation callbacks
Application → LobbyManager → Steam Matchmaking + Friends Overlay
Application → SteamTransport → SteamNetworkingSockets + NetworkingUtils + SDR
```

Failure modes: missing/incorrect `steam_appid.txt`, Steam not running/logged in, missing interfaces, AppID mismatch, Lobby create/join/write failures, ownership migration, unauthorized member, P2P state failure, send/receive failure, unavailable relay candidates. See [[SteamRuntime]], [[LobbyManager]], [[SteamTransport]], [[Error Handling]].

## Local and target networking

```text
Client local app → TcpServer/UdpForwarder → TunnelSession
TunnelSession Host → TcpConnector/UdpForwarder → target game/application server
```

All Client listeners and status HTTP bind to 127.0.0.1. `target_host` may be DNS or unicast IP and is resolved asynchronously. TCP proves reachability by connect; UDP `connect()` only prepares a destination and does not prove server availability.

## Filesystem and Windows APIs

- `GetModuleFileNameW` — executable-relative runtime paths;
- `BCryptGenRandom` — session nonce;
- `SetConsoleCtrlHandler` — Ctrl+C/Break/Close request;
- `ShellExecuteW` — default browser opening;
- filesystem streams — config, AppID, web assets and logs.

## Browser

`StatusHttpServer` serves exactly `/`, `/index.html`, `/styles.css`, `/app.js`, `/api/status` and a guarded POST kick route. `web/app.js` polls every second and uses DOM `textContent` for untrusted values. There is no CDN or external browser request.

## Third-party libraries

Asio, CLI11, nlohmann/json and spdlog/fmt are runtime/build dependencies; Catch2 is test-only. License notices live in `LICENSES.txt`. No database, cloud service, Telegram, proxy, storage service or caching integration exists.

