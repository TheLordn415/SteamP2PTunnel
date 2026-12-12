---
title: Testing
type: quality
status: active
tags: [project/steam-network-lobby, documentation/testing]
---

# Testing

## Infrastructure

Catch2 3 tests are split by CMake into `steam_tunnel_unit_tests` and `steam_tunnel_integration_tests`; `catch_discover_tests()` registers each `TEST_CASE` separately. Two CTest smoke cases execute `steam-tunnel version` and `steam-tunnel --help`.

## Current automated suite

- **58 unit:** CLI, config/default file, runtime paths, Lobby metadata/pure membership rules, nonce, protocol codec, Steam diagnostic/result mapping, status serialization/opener, logging throttle.
- **32 integration:** loopback TCP/UDP, combined listener rollback, status HTTP routes/kick controls, TunnelSession handshake/channel/data flow/backpressure/drop behavior using injected test transport.
- **2 smoke:** version and help.

Run on 2026-08-24: **100%, 92/92 passed in 6.42 s** using existing Release build.

## Strongly covered behavior

- strict config and frame validation;
- TCP bidirectional bridge and repeated Client stream;
- UDP boundaries, empty/max datagrams, sender lock and drop semantics;
- combined TCP/UDP same-port atomic bind;
- Host/Client TunnelSession bridge without real Steam;
- status assets/snapshot/kick authorization;
- wrong nonce and queue overflow recovery.

## Critical gaps

- no automated `SteamAPI_Init`, real Lobby/Overlay/membership callback or SteamNetworkingSockets P2P/SDR path;
- `SteamTransport` tests only pure mapping helpers, not handle lifecycle;
- no Application-level test for Host/Client orchestration, reconnect 1/2/4, forced POP fallback, ownership migration or shutdown ordering;
- no test of peer idle/heartbeat interaction — this allowed [[Technical Debt#TD-01 — Idle timeout can preempt heartbeat]];
- no load/soak/fuzz test for wire parser, queues or many peers;
- browser JavaScript has no DOM/e2e test;
- no measured coverage percentage and no CI pipeline.

## Manual testing

The acceptance path covers `check-steam`, invitation and manual Lobby ID, TCP/UDP/BOTH, multiple clients, reconnect, target failure, status UI, and kick. It requires two Steam accounts on separate computers or isolated sessions. [Manual testing checklist](../../../DEVELOPER-GUIDE.md#ручная-проверка)

No coverage claim is made beyond the observed test inventory/results.

