---
title: Components
type: index
status: active
tags:
  - project/steam-network-lobby
  - documentation/components
---

# Components

## Application/Core

- [[Application]] — процесс, modes, lifecycle, callbacks, reconnect policy.
- [[TunnelSession]] — peer-level state machine и TCP/UDP bridge.
- [[TunnelProtocol]] — wire format и validation.
- [[CLI and Configuration]] — CLI, JSON config и runtime paths.

## Steam integration

- [[SteamRuntime]] — SteamAPI lifetime, local identity, invitation callback.
- [[LobbyManager]] — Lobby metadata, membership и kick message.
- [[SteamTransport]] — SteamNetworkingSockets P2P/SDR adapter.

## Local networking

- [[ClientListeners]] — atomic loopback bind.
- [[TCP Infrastructure]] — `TcpServer` + `TcpConnector`.
- [[UDP Forwarder]] — Client sender association + Host connected socket.

## Observability

- [[Status Subsystem]] — snapshot, HTTP routes, browser UI, queued kick.
- [[Logging and Diagnostics]] — spdlog, event levels, repeated error throttle.

![[Project.base#All Components]]

Компоненты связаны реальными call/dependency links; карта верхнего уровня находится в [[Architecture.canvas]].

