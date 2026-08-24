---
title: Architecture
type: architecture
status: active
tags:
  - project/steam-network-lobby
  - documentation/architecture
---

# Architecture

## Стиль

Фактическая архитектура — **custom orchestration + event-driven I/O** с несколькими адаптерами инфраструктуры. Она похожа на layered architecture, но не является строгой layered/clean/hexagonal системой:

- `Application::Impl` — composition root, application service и часть policy/state machine одновременно;
- Steam adapters — [[SteamRuntime]], [[LobbyManager]], [[SteamTransport]];
- transport core — [[TunnelSession]] и [[TunnelProtocol]];
- local I/O — [[ClientListeners]], [[TCP Infrastructure]], [[UDP Forwarder]];
- observability — [[Status Subsystem]] и logging;
- config/input boundary — [[CLI and Configuration]].

Зависимости в основном направлены от orchestration к инфраструктуре. Исключение: `config.cpp` знает `TunnelProtocol::max_tcp_data_payload_size`, а `SessionEventLogger` включает `TunnelSession` types; это небольшая поперечная связанность.

## Dependency diagram

```mermaid
flowchart LR
    Main[main / CLI] --> App[Application::Impl]
    Config[CLI + Config + RuntimePaths] --> App
    App --> Runtime[SteamRuntime]
    App --> Lobby[LobbyManager]
    App --> Transport[SteamTransport]
    App --> Session[TunnelSession per peer]
    App --> Listeners[ClientListeners]
    App --> Status[StatusHttpServer / Snapshot]
    Session --> Protocol[TunnelProtocol]
    Session --> Connector[TcpConnector]
    Session --> UDP[UdpForwarder]
    Listeners --> TcpServer[TcpServer]
    Listeners --> UDP
    Runtime --> Steam[Steam Client API]
    Lobby --> Steam
    Transport --> SNS[SteamNetworkingSockets / SDR]
    Connector --> Target[Host target TCP server]
    UDP --> TargetUDP[Host target UDP server]
    TcpServer --> Local[Client local game/app]
    UDP --> Local
    Status --> Browser[Loopback browser]
```

## Runtime ownership

`Application::Impl` владеет `SteamRuntime`, `LobbyManager`, `SteamTransport`, signal guard, status server, Client listeners, всеми sessions и двумя `std::jthread`. `TunnelSession` владеет protocol-specific sockets/timers/queues, но получает non-owning callbacks в transport/application. `SteamRuntime` должен жить дольше всех Steam wrappers; порядок shutdown в `Application::Impl::shutdown()` это соблюдает.

## Control planes и data plane

- **Steam control plane:** Lobby create/join, metadata, membership callbacks, kick chat message.
- **Application control plane:** session handshake, channel open/close/error, heartbeat, reconnect/POP policy.
- **Data plane:** reliable `tcp_data` и unreliable `udp_datagram` frames через [[SteamTransport]].
- **Local observability plane:** immutable [[Status Subsystem|StatusSnapshot]] через loopback HTTP; kick request возвращается ограниченной очередью на main thread.

## Architectural boundaries

| Boundary | Input | Output / side effects |
| --- | --- | --- |
| CLI/config | argv, JSON, executable path | validated `CliOptions`, `AppConfig`, default config file |
| Steam runtime | `steam_appid.txt`, logged-in Steam client | identity, callbacks, relay initialization |
| Lobby | metadata and Steam callbacks | active Lobby state/members/chat control |
| P2P transport | connection callbacks and wire messages | accepted/closed connections, poll-group messages |
| Session | frames + local socket bytes/datagrams | framed P2P messages, target/local socket I/O |
| Status | main-thread snapshot | HTTP JSON/assets, queued Host control |

## Critical invariants

- Steam API usage and callbacks remain on main thread; HTTP/Asio code consumes copies or queues requests.
- Every `TunnelSession` serializes mutable state on its own Asio strand; lock-free readers see atomic snapshots.
- Host accepts only active Lobby members, rejects local/self/kicked/over-capacity peers.
- Client validates project/protocol/app/tunnel/owner/nonce before P2P.
- Client listeners bind only `127.0.0.1`; BOTH binds TCP+UDP atomically to the same number.
- channel `0` is session control, TCP uses nonzero generated ID, UDP uses fixed channel `1`.

## Coupling hotspots

`src/application.cpp` is the main hotspot: it knows every major subsystem, 25+ mutable runtime fields and all cross-thread queues. [[TunnelSession]] is the second hotspot, combining peer handshake, TCP channel, UDP forwarding, heartbeat, backpressure and counters. There are no cyclic header dependencies, but these two classes carry most behavioral complexity. См. [[Dependencies]] и [[Technical Debt]].

Визуальная карта: [[Architecture.canvas]].

