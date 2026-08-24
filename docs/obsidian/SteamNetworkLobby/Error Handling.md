---
title: Error Handling
type: architecture
status: active
tags: [project/steam-network-lobby, documentation/errors]
---

# Error Handling

## Error taxonomy

Boundary-specific exceptions: `CliError`, `ConfigError`, `SteamRuntimeError`, `LobbyError`, `SteamTransportError`, `ProtocolError`, `TcpServerError`, `ClientListenersError`, `UdpForwarderError`, `StatusHttpServerError`, `SessionNonceError`.

`main()` maps CLI help to 0, CLI validation to 2, and all other `std::exception` failures to 1. `Application::run()` wraps initialized runtime work so partial failures call idempotent `shutdown()`.

## Session recovery

- malformed/incompatible frame → `error` frame + peer transport close;
- rejected session identity/version/type/nonce → response code 1 + connection termination;
- unavailable TCP target → TCP open result code 2, channel resources cleared, peer session remains reusable;
- TCP EOF/reset → close only TCP channel; BOTH UDP can continue;
- queue overflow → close only TCP channel;
- UDP expected queue pressure or busy single-send slot → counted drop, no peer close;
- Host UDP runtime socket error → status `error`, throttled warning, later send triggers resolve/reconnect;
- peer idle or handshake timeout → entire session/transport close.

## P2P recovery

Client disconnect schedules three reconnects after 1, 2 and 4 seconds. Exhaustion starts relay discovery (up to 10 s), ranks directly reachable POPs and attempts up to configured limit one per second. Lobby membership/owner is revalidated before each attempt; failure becomes fatal instead of reconnecting to a migrated/stale Lobby.

## Logging

P2P disconnect includes state transition, numeric/symbolic end reason, debug text, relay POP and detailed status. Session lifecycle is info; UDP success is trace; identical UDP runtime errors are throttled per session/key for 30 s. См. [[Logging and Diagnostics]].

## Graceful shutdown

Signal handler only flips atomic `stop_requested`. Main thread owns teardown. Steam transport closes known connections, Host leaves Lobby, work guard is reset, `io_context` is stopped and `std::jthread` destructors join.

## Lost/silent errors

- TCP/status accept loops ignore individual accept errors and continue unless aborted; no log is emitted.
- HTTP request parse/read/write errors are not logged; failed clients are simply closed/destroyed.
- `begin_host_udp_prepare()` converts any synchronous exception to generic `invalid_argument`, losing the original message.
- `LobbyManager::set_session_status()` returns bool but is not called by Application.
- Status browser launch failure is deliberately warning-only and never retried.

Связано: [[Technical Debt]], [[Client Join and Recovery]].

