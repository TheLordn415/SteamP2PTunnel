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

- inspect Steam pending reliable bytes before each read/send;
- pause local reads at ≥75% queue limit;
- poll every 10 ms; resume at ≤50%;
- close TCP channel at hard limit;
- incoming local TCP write queue has the same configured cap.

## Close/error behavior

EOF/reset/cancel normally sends `tcp_close`; other I/O errors use code 1; overflow code 2. Close cancels connector/timers/socket and clears queues, but peer session and UDP remain. A protocol mismatch references inactive channel and terminates the whole peer as violation.

Source: `TunnelSession::try_attach_client_socket()`, `handle_tcp_open()`, `begin_host_backend_connect()`, `begin_tcp_read()`, `enqueue_tcp_write()`, `close_stream()`.

Related: [[TunnelSession]], [[TunnelProtocol]], [[TCP Infrastructure]].

