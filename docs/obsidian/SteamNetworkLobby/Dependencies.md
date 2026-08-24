---
title: Dependencies
type: reference
status: active
tags: [project/steam-network-lobby, documentation/dependencies]
---

# Dependencies

## Build dependency graph

```mermaid
flowchart TD
    EXE[steam-tunnel] --> Core[steam_tunnel_core]
    EXE --> SteamLib[steam_tunnel_steam]
    SteamLib --> Core
    SteamLib --> SDK[Steamworks SDK]
    Core --> Asio
    Core --> CLI11
    Core --> JSON[nlohmann/json]
    Core --> Spdlog
    Core --> Win[bcrypt + shell32]
    Unit[unit tests] --> Core
    Unit --> SteamLib
    Unit --> Catch2
    Integration[integration tests] --> Core
    Integration --> SteamLib
    Integration --> Catch2
```

`vcpkg.json` pins a baseline and declares Asio, Catch2, CLI11, nlohmann-json and spdlog. Steamworks is found separately by `cmake/FindSteamworks.cmake`; its SDK version is not encoded in the repository.

## Component dependency map

| Component | Depends on | Used by |
| --- | --- | --- |
| [[Application]] | every runtime subsystem | `main()` |
| [[SteamRuntime]] | SteamAPI, Windows file path | Application |
| [[LobbyManager]] | Steam Matchmaking/Friends/User | Application |
| [[SteamTransport]] | SteamNetworkingSockets/Utils | Application, session callbacks |
| [[TunnelSession]] | Asio, Protocol, TcpConnector, UdpForwarder, callback ports | Application |
| [[TunnelProtocol]] | config `ConnectionType` | TunnelSession, tests, config minimum queue validation |
| [[ClientListeners]] | TcpServer, UdpForwarder, config helpers | Application |
| [[Status Subsystem]] | Asio, snapshot serializer, filesystem, browser shell | Application, browser |

## Coupling observations

- Нет header-level dependency cycles.
- `Application::Impl` is a high fan-out component and a de facto service locator for runtime callbacks.
- `TunnelSession` uses callback injection for SteamTransport, which allows test transport simulation, but directly constructs `TcpConnector` and `UdpForwarder`.
- Steam adapters call global Steamworks accessors (`SteamMatchmaking()`, `SteamNetworkingSockets()`), making full mocking difficult.
- `SessionEventLogger` depends on `TunnelSession` enums; `config.cpp` depends on a protocol payload constant.

Связано: [[Architecture]], [[Technical Debt]].

