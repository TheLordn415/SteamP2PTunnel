---
title: Glossary
type: reference
status: active
tags: [project/steam-network-lobby, documentation/glossary]
---

# Glossary

| Term | Meaning |
| --- | --- |
| AppID 480 / Spacewar | Shared Steam test AppID used by this prototype; not a published product identity. [[SteamRuntime]] |
| Lobby | Friends Only Steam Matchmaking room used for discovery, metadata and membership authorization. [[LobbyManager]] |
| Lobby owner / Host | Steam user expected to own the active Lobby and run target-side tunnel. Ownership migration invalidates the run. |
| Client | Peer that validates Lobby, connects to Host and exposes loopback endpoints. [[Client Join and Recovery]] |
| SteamID | 64-bit Steam user identifier; serialized to browser JSON as a string. |
| session nonce | BCrypt-generated 128-bit value published in Lobby metadata and required in session handshake. |
| peer session | One Host↔Client logical tunnel over one P2P connection. [[TunnelSession]] |
| channel 0 | Session-control scope: open response, ping/pong and connection-level error. |
| TCP channel | Reusable single stream scope with generated nonzero ID. |
| UDP channel | Fixed channel ID 1; one datagram per frame. |
| SDR | Steam Datagram Relay network used by SteamNetworkingSockets. |
| POP | SDR point of presence/relay cluster; fallback candidates are ranked by direct ping. |
| poll group | SteamNetworkingSockets handle that lets [[SteamTransport]] drain messages from all connections. |
| strand | Asio serialized executor used to protect a component's mutable async state without a component-level mutex. [[Concurrency]] |
| backpressure | Pausing TCP reads when the estimated Steam queue delay or queued bytes reach the TCP thresholds. [[TCP Forwarding Flow#Backpressure]] |
| `UnreliableNoDelay` | Steam send mode for UDP frames; expected pressure can produce a counted drop. |
| BOTH | Configuration enabling TCP and UDP on the same numeric Client port. |
| status snapshot | Immutable, atomically published browser-facing copy of application/player metrics. [[Status Subsystem]] |
| kick deny-list | Host in-memory set preventing a kicked SteamID from reconnecting during the same run. |

