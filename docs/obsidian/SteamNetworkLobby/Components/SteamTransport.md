---
title: SteamTransport
component: SteamTransport
type: integration
layer: steam-infrastructure
responsibility: Adapt SteamNetworkingSockets P2P connections, messaging and SDR diagnostics
status: active
critical: true
tags: [project/steam-network-lobby, component/steam]
---

# SteamTransport

## Location/purpose

`steam_transport.hpp/cpp`; owns one P2P listen socket, shared poll group and inbound/outbound connection records.

## Public API

`start_listener()`, `connect()`, `send()`, `receive_messages()`, `close_connection()`, `shutdown()`, authorization/event handlers, connection metrics, relay discovery/ranking and forced relay cluster.

## Dependencies / used by

SteamNetworkingSockets and SteamNetworkingUtils. [[Application]] owns it and supplies per-connection callbacks to [[TunnelSession]].

## State/lifecycle

RAII-registers connection-state callback. Mutex protects `connections_` and handler functors; Steam handles are closed/destroyed on shutdown/destructor. Received Steam messages are copied into owned `vector<byte>` and released immediately.

## Important behavior

- Host inbound Connecting event is authorized before `AcceptConnection` and poll-group assignment.
- reliable frames treat any non-OK send as exception; unreliable `Ignored/LimitExceeded` becomes a normal drop.
- receive batch is capped at 64 per call; Application drains at most four batches/tick.
- exposes ping, quality, queue/rate and relay POP metrics.
- POP candidates with direct ping are sorted/deduplicated.

## Errors/concurrency

Handle creation/assignment/receive/send failures throw `SteamTransportError`; connection-state failures emit rich event then close. Handler is copied outside mutex before call, avoiding re-entry lock. Normal Steam calls occur under Application's main-thread convention; status readers never call this object.

## Limitations

Direct global Steam interfaces are hard to mock; automated tests cover only pure helper mappings. See [[Technical Debt#TD-03 — Real Steam behavior lacks automated tests]].

