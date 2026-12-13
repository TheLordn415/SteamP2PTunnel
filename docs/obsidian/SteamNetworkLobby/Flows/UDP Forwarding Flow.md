---
title: UDP Forwarding Flow
type: flow
status: active
tags: [project/steam-network-lobby, flow/udp]
---

# UDP Forwarding Flow

## Preparation

For UDP/BOTH, Host prepares a connected target UDP socket during session handshake. Initial resolve/connect failure rejects the entire peer session with backend-unavailable. Client listener is bound only after session ready.

## Datagram sequence

```mermaid
sequenceDiagram
    participant App as Client local app
    participant CF as Client UdpForwarder
    participant CS as Client TunnelSession
    participant Steam
    participant HS as Host TunnelSession
    participant HF as Host UdpForwarder
    participant Target
    App->>CF: datagram from endpoint E
    CF->>CF: remember/validate E
    CF->>CS: complete datagram
    CS->>Steam: udp_datagram channel 1 / UnreliableNoDelay
    Steam->>HS: complete frame or loss
    HS->>HF: try_send
    HF->>Target: one UDP datagram
    Target-->>HF: reply
    HF-->>HS: datagram
    HS-->>Steam: unreliable frame
    Steam-->>CS: frame
    CS-->>CF: try_send to E
    CF-->>App: reply datagram
```

## Semantics

- payload 0..65,507 bytes; no fragmentation, aggregation or reordering repair;
- one in-flight local UDP write per UdpForwarder and up to eight outstanding datagrams including that write; a new datagram past the limit is counted as a drop;
- Steam `Ignored`/`LimitExceeded` for unreliable send becomes counted drop;
- Client first sender owns replies; other endpoints drop until inactivity reaches `idle_timeout_seconds`;
- UDP state/error is independent of active TCP in BOTH.

## Runtime socket recovery

Host receive/send failure closes its socket and emits an error. Pending writes may wait within the UDP queue limit while DNS and socket preparation retry. This recovery is local to UDP.

Source: `UdpForwarder::begin_receive()/try_send()/begin_host_resolve()`, `TunnelSession::receive_local_udp_datagram()/handle_udp_datagram()/begin_host_udp_prepare()`.

Related: [[UDP Forwarder]], [[Logging and Diagnostics]], [[Data Flow]].

