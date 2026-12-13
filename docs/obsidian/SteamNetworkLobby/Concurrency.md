---
title: Concurrency
type: architecture
status: active
tags: [project/steam-network-lobby, documentation/concurrency]
---

# Concurrency

## Execution model

- **Main thread:** configuration, Steam API lifetime, `SteamAPI_RunCallbacks`, Lobby/transport maps, reconnect policy, console input, status snapshot creation and cross-thread queue drains.
- **Steam receive thread:** polls the Steam receive group while at least one peer session exists and posts owned messages to their session strands. Waits up to the next 2 ms timer expiration between drain passes. The main thread makes a connection visible to the receive group after starting the session strand.
- **Two Asio `std::jthread`:** TCP/UDP/HTTP accept/read/write, DNS resolve, timers and TunnelSession state machines.
- **Per-object strands:** `TunnelSession`, `TcpServer`, `TcpConnector`, `UdpForwarder`, `StatusHttpServer` serialize their own async handlers.

## Cross-thread communication

| Direction | Mechanism |
| --- | --- |
| main → session/network | `asio::post` / `dispatch` |
| Steam receive → session | Lookup under the session registry mutex, then post to the strand |
| session → main transport close | `pending_transport_closes_` + mutex |
| session → main Client listeners ready | `pending_client_ready_` + mutex |
| HTTP → main kick | bounded `pending_kicks_` + mutex |
| main → HTTP readers | `atomic<shared_ptr<const StatusSnapshot>>` |
| observable session state/counters | atomics |
| SteamTransport connection map/handlers | mutex |
| Ctrl+C handler → main | atomic bool |

## Ownership and cancellation

Async objects use `shared_from_this()` to survive handlers and weak references for stop callbacks. Timers/socket operations are cancelled in `clear_stream_resources()`, `terminate()` or each component's `stop()`. Application stops `io_context` after requesting component stop and joins both threads.

## Shared resources

- global Steamworks process state and callbacks (main-thread convention);
- Session registry writes (main thread, with a mutex shared with the reader), Lobby and reconnect state (main thread);
- SteamTransport `connections_` and callback functors (mutex);
- immutable status snapshot (atomic shared pointer);
- three bounded/unbounded vectors guarded by separate mutexes; kick queue is capped at 32, close/ready queues are not explicitly capped.

## Race/deadlock assessment

No explicit lock cycle was found. User-facing session state is atomic while mutable session internals stay on a strand. SteamTransport copies handlers out of its mutex before invocation, preventing handler re-entry deadlock. Potential risks are lifecycle complexity rather than a confirmed race: stop methods often post cleanup and Application soon calls `io_context.stop()`, relying on object destructors for final socket closure if queued cleanup does not execute.

The main loop requests a 10 ms sleep between passes. The receive thread waits on a Windows timer and a stop event. Shutdown joins it before cancelling sessions and destroying the Steam poll group. См. [[Technical Debt]].

