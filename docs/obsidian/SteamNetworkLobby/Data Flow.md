---
title: Data Flow
type: architecture
status: active
tags: [project/steam-network-lobby, documentation/data-flow]
---

# Data Flow

## Источники данных

| Data | Origin | Transformation | Destination |
| --- | --- | --- | --- |
| CLI options | `argv` | CLI11 validation, `+connect_lobby` normalization | `CliOptions` → [[Application]] |
| Runtime config | `config.json` or defaults | strict JSON types/allowlist/invariants + Host CLI overrides | `AppConfig` |
| Steam identity | local Steam client | SteamID + sanitized persona name | authorization, logs, status |
| Lobby metadata | Host `LobbyMetadata` | string encoding in Steam Lobby | Client compatibility/auth checks |
| TCP bytes | Client loopback socket / Host target socket | aggregate ≤2 ms, frame ≤32 KiB | reliable Steam message → opposite TCP socket |
| UDP datagram | Client endpoint / Host target | one frame, no fragmentation/aggregation | `UnreliableNoDelay` → opposite UDP socket |
| connection metrics | SteamNetworkingSockets | copied into immutable snapshot | `/api/status` JSON → browser |
| Host kick target | browser DOM | path + headers + snapshot validation | bounded queue → main thread → Lobby/P2P |

## TCP data path

```text
Client local application
→ TcpServer accepted socket
→ TunnelSession aggregate_buffer
→ TunnelProtocol tcp_data
→ SteamTransport reliable queue
→ Host TunnelSession tcp_write_queue
→ target TCP socket
```

Reverse traffic uses the same components in the opposite direction. Byte order is preserved by reliable Steam delivery and `asio::async_write`. См. [[TCP Forwarding Flow]].

## UDP data path

```text
Client local sender endpoint
→ UdpForwarder receive_from
→ TunnelSession udp_datagram channel 1
→ Steam UnreliableNoDelay
→ Host TunnelSession
→ connected UdpForwarder
→ target UDP server
```

Replies return to the single remembered Client endpoint. A second local sender is dropped until the configured idle timeout. См. [[UDP Forwarding Flow]].

## Stored state

There is no database or persistent session store. Durable/local files are:

- `config.json` — created only if missing; existing content is preserved;
- `steam_appid.txt` — AppID identity input;
- `logs/steam-tunnel-YYYY-MM-DD.log` — operational diagnostics;
- shipped web assets and executable dependencies.

Runtime state is in memory: Lobby ID/owner/members, session nonce, P2P handles, sessions, queues, counters, nickname cache, kicked SteamID deny-list and status snapshot.

## Sensitive data

- No password, API key, token, cookie or proxy credential is read by project code.
- Steam authentication remains inside the local Steam client/Steamworks runtime.
- The session nonce is security-relevant but published as Lobby metadata and is not a secret; it binds the P2P handshake to the current Lobby session.
- SteamIDs, persona names, Lobby IDs, relay POP and error diagnostics appear in logs/status. They are identifiers/telemetry and may be privacy-sensitive.
- Target host/port may disclose local network topology in local config/log output.

No real secrets are reproduced in this documentation. См. [[Security]].

