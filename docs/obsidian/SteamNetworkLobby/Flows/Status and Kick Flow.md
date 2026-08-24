---
title: Status and Kick Flow
type: flow
status: active
tags: [project/steam-network-lobby, flow/status]
---

# Status and Kick Flow

## Read path

```mermaid
sequenceDiagram
    participant Main as Application main thread
    participant Atom as atomic immutable snapshot
    participant HTTP as StatusHttpServer
    participant UI as web/app.js
    Main->>Main: collect Lobby/session/Steam metrics every 1 s
    Main->>Atom: store shared_ptr<const StatusSnapshot>
    UI->>HTTP: GET /api/status every 1 s
    HTTP->>Atom: load snapshot
    HTTP-->>UI: schema v2 JSON
    UI->>UI: render using textContent
```

The HTTP path never invokes Steam API or reads mutable sessions. SteamIDs/Lobby IDs serialize as decimal strings to preserve 64-bit precision in JavaScript.

## Kick control path

```mermaid
sequenceDiagram
    participant UI
    participant HTTP
    participant Queue as bounded kick queue
    participant Main
    participant Lobby
    participant P2P
    UI->>HTTP: POST /api/players/{id}/kick + control header
    HTTP->>HTTP: loopback Host + snapshot/member checks
    HTTP->>Queue: enqueue(id), max 32
    HTTP-->>UI: 202 Accepted
    Main->>Queue: drain
    Main->>Lobby: revalidate current owner/member
    Main->>Lobby: send owner chat leave request
    Main->>P2P: close peer session
    Main->>Main: add id to kicked deny-list
```

Client accepts the chat command only from the current Lobby owner, leaves Lobby and fails the run. Because Steam has no forced member removal API here, an obsolete Client can remain listed but cannot reconnect to the running Host.

## Browser opening

Status server starts before mode flow; auto-open is scheduled after Host Lobby creation or Client metadata validation and performed once on main thread via `ShellExecuteW`. Failure is warning-only and never retried.

Source: `Application::publish_status_snapshot()/drain_kick_requests()`, `StatusHttpServer::HttpSession`, `LobbyManager::request_member_leave()/on_lobby_chat_message()`, `web/app.js`.

Related: [[Status Subsystem]], [[Security]].

