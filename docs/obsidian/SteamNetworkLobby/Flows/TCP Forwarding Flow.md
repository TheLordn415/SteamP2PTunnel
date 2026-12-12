---
title: TCP Forwarding Flow
type: flow
status: active
tags: [project/steam-network-lobby, flow/tcp]
---

# TCP Forwarding Flow

## Channel open

```mermaid
sequenceDiagram
    participant Local as Client local app
    participant CS as Client TunnelSession
    participant Steam as Steam P2P
    participant HS as Host TunnelSession
    participant Target as Target TCP server
    Local->>CS: TcpServer accepts socket
    CS->>Steam: tcp_open(channel N), reliable
    Steam->>HS: tcp_open
    HS->>Target: async resolve/connect with timeout
    alt connected
        HS->>Steam: tcp_open_response(0)
        Steam->>CS: success
        CS->>Local: channel active
    else failure
        HS->>Steam: response code 2
        CS->>Local: close local stream
    end
```

Only one TCP slot may be claimed. Channel IDs increment and skip zero; after close a new local connection gets a new ID.

## Data transfer

Local reads are aggregated for up to 2 ms and split at 32 KiB. Each `tcp_data` is reliable. Receiver validates active channel and enqueues owned payload; `asio::async_write` preserves full-frame byte delivery to socket.

## Backpressure

- Check Steam's send queue before each read or send. Only bytes waiting to be sent count toward the latency estimate. In-flight bytes also count toward the hard byte limit.
- Pause reads at 50 ms estimated queue delay or 75% of the byte limit. Check again every 10 ms and resume when both measures fall to 25 ms and 50% or below.
- Size the next read using Steam's send rate and remaining queue budget, with a small packet allowance. Reserve space for data already gathered locally and the frame header.
- Keep the configured byte cap for the incoming write queue and close the TCP channel if a data send exceeds the hard byte limit.

## Close/error behavior

EOF/reset/cancel normally sends `tcp_close`; other I/O errors use code 1; overflow code 2. Close cancels connector/timers/socket and clears queues, but peer session and UDP remain. A protocol mismatch references inactive channel and terminates the whole peer as violation.

Source: `TunnelSession::try_attach_client_socket()`, `handle_tcp_open()`, `begin_host_backend_connect()`, `begin_tcp_read()`, `enqueue_tcp_write()`, `close_stream()`.

Related: [[TunnelSession]], [[TunnelProtocol]], [[TCP Infrastructure]].

