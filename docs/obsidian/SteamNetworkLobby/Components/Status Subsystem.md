---
title: Status Subsystem
component: Status Subsystem
type: integration
layer: observability
responsibility: Publish immutable status and local Host control through loopback HTTP/UI
status: active
critical: false
tags: [project/steam-network-lobby, component/status]
---

# Status Subsystem

## Location

`status_snapshot.hpp/cpp`, `status_http_server.hpp/cpp`, `status_page_opener.hpp/cpp`, `web/index.html`, `web/app.js`, `web/styles.css`; projection in `Application::Impl::publish_status_snapshot()`.

## Public API

Snapshot serializer; HTTP server `start/stop/port/running`; `StatusPageOpener::open_once()`.

## Dependencies / used by

Asio, nlohmann/json, filesystem, Windows ShellExecute and browser. [[Application]] publishes snapshot and receives kick queue request.

## Data/state/lifecycle

Once per second main thread copies Lobby/session/transport metrics into `shared_ptr<const StatusSnapshot>` and atomically publishes it. HTTP sessions read only that pointer and preloaded assets; they never call Steam or live sessions. Browser polls `/api/status` every second.

## Routes and control

GET known assets and `/api/status`; all else 404. POST `/api/players/{SteamID}/kick` requires control/loopback Host headers, Host mode, active Lobby and kickable member; it enqueues a capped request and returns 202. Main thread revalidates owner/member/deny-list before action.

## Errors/security/concurrency

Missing/invalid assets or bind failure abort status-server startup and therefore Application startup when enabled. CSP, nosniff, frame deny and no-store headers are added. Values render via `textContent`. Status snapshot is cross-thread immutable; HTTP async work uses Asio executor/strand.

## Failure modes/limits

No request timeout or HTTP logging, no authentication token, no browser e2e tests, assets cached only at server startup, exact configured port (0 disallowed by config). See [[Status and Kick Flow]], [[Security]], [[Technical Debt]].

