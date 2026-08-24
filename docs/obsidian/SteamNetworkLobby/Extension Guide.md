---
title: Extension Guide
type: guide
status: active
tags: [project/steam-network-lobby, documentation/extension]
---

# Extension Guide

## Add a configuration setting

1. Add typed default to `AppConfig` in `include/steam_tunnel/config.hpp`.
2. Add exact key to allowlist/default JSON/read path in `src/config.cpp`.
3. Add invariant to `validate_config()` and update `config/config.example.json`.
4. Pass the value explicitly from [[Application]] to its consumer; do not let low-level code read JSON/global state.
5. Add config/default-file tests and update [[Configuration]].

## Add a CLI option/command

Extend `Command`, `CliOptions` and `parse_cli()`; keep CLI parsing free of Steam/I/O side effects. Dispatch in `Application::Impl::run()` or an extracted controller. Add `tests/cli_tests.cpp` and smoke test if the command can run without Steam.

## Add a protocol frame

Update `FrameType`, codec helpers and `TunnelProtocol::validate()`; select channel scope and hard payload limit explicitly. Add round-trip/malformed/boundary tests, then add handler state checks in `TunnelSession::handle_frame()`. Bump `TunnelProtocol::version` for incompatible wire changes and align Lobby metadata/README.

## Add another TCP channel

Current design has one `tcp_socket_`, channel ID and write queue. Supporting multiple simultaneous channels is not a local edit: introduce a per-channel object/map holding socket, connector, queues, timers and state, then route frames by ID. Preserve per-channel queue limits and decide how Client listeners select channels. This is a structural extension point, not an existing plug-in interface.

## Add another transport/provider

`TunnelSession` already depends on send/pending/close callbacks, which is the best seam. Define a provider interface matching those callbacks plus receive/events; move Steam-specific handle maps out of Application before adding another provider. Lobby/discovery also needs its own interface because [[LobbyManager]] directly uses Steam globals.

## Add an external target protocol

For a new datagram/stream type, prefer a new adapter analogous to [[TCP Infrastructure]]/[[UDP Forwarder]] and keep framing/state policy in a dedicated channel object. Avoid growing `TunnelSession` switch/state fields indefinitely.

## Extend status UI/schema

1. Add immutable fields to `StatusSnapshot`/`PlayerStatus`.
2. Populate them on main thread in `publish_status_snapshot()`.
3. Serialize with 64-bit identifiers as strings.
4. Update `web/app.js` using `textContent`, not `innerHTML`.
5. Add serializer + HTTP tests; add browser/DOM tests for interactive changes.

## Add logging/recovery behavior

Use `SessionEventKind` and `SessionEventLogger`; high-frequency events belong at trace or behind `RepeatedEventThrottle`. Cross from Asio to Steam main thread through an explicit bounded queue, never by calling Steam API from an I/O handler.

## Checklist for safe extension

- preserve loopback-only local exposure unless requirements explicitly change;
- preserve Lobby/owner/nonce authorization chain;
- state ownership and thread affinity in the component API;
- bound every incoming payload and queue;
- add shutdown/cancellation behavior;
- update [[Architecture]], [[Runtime Flows]], [[Security]] and [[Testing]].

