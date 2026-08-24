---
title: Host Lifecycle
type: flow
status: active
tags: [project/steam-network-lobby, flow/host]
---

# Host Lifecycle

## Sequence

```mermaid
sequenceDiagram
    participant App as Application
    participant Lobby as LobbyManager
    participant Steam as SteamTransport
    participant Peer as Client peer
    participant Session as Host TunnelSession
    App->>App: generate_session_nonce()
    App->>Lobby: create_lobby(metadata, max_clients+1 capacity)
    Lobby-->>App: LobbyCreated + metadata written
    App->>Steam: start_listener(virtual_port)
    App->>Lobby: invite_friends()
    Peer->>Steam: inbound P2P Connecting
    Steam->>App: authorization(remote SteamID)
    App->>Lobby: owner/membership snapshot
    App-->>Steam: member && not self/kicked && capacity
    Steam->>Peer: AcceptConnection + poll group
    Steam-->>App: connected event
    App->>Session: create(role=host), start()
    Peer->>Session: session_open(version, type, nonce)
    Session-->>Peer: session_open_response
```

Source: `Application::start_host()`, `SteamTransport::on_connection_status_changed()`, `Application::create_host_session()`, `TunnelSession::handle_session_open()`.

## Authorization checks

Host must still be expected Lobby owner and local member; remote must be current member, non-self, not kicked and under capacity. Authorization is rechecked again before creating Host session.

## Per-client isolation

Each accepted connection becomes a separate [[TunnelSession]] with its own target TCP connector/socket, target UDP forwarder, queues, timers and counters. All sessions share config target and [[SteamTransport]] poll group, but not channel state.

## Health and failure

Lobby owner/member health is polled once per second and on relevant callbacks. Ownership migration/local departure is fatal; Host does not attempt to recreate Lobby automatically. Individual remote departure closes only that member session. A Host kick adds permanent-for-run deny-list and closes that peer. See [[Status and Kick Flow]].

