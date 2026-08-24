---
title: ClientListeners
component: ClientListeners
type: component
layer: local-network
responsibility: Atomically bind enabled Client protocols to one loopback port
status: active
critical: true
tags: [project/steam-network-lobby, component/network]
---

# ClientListeners

## Location/public API

`client_listeners.hpp/cpp`; `start(options, tcp_handler, udp_handler, ...)`, `stop()`, `try_send_udp()`, port/running snapshots.

## Responsibility and behavior

Scans an explicit port or configured inclusive range. For each candidate it constructs [[TCP Infrastructure|TcpServer]] and/or [[UDP Forwarder]]. In BOTH mode both protocols must bind the same number; any partial success is stopped and the next candidate is tried. On success it owns the listener shared pointers.

## Dependencies / used by

Depends on config connection helpers, TcpServer and UdpForwarder. Created by [[Application]] only after Client [[TunnelSession]] handshake ready callback.

## State/lifecycle

Stores non-owning `io_context`, shared listener objects and atomic selected port. Single start per active instance; `stop()` is safe and resets children.

## Inputs/outputs/side effects

Inputs: bind host, range/override, connection type, UDP sender idle timeout and data callbacks. Output: selected number. Side effect: opens loopback sockets and accepts/delivers local traffic.

## Errors/concurrency

Invalid handlers/range or no bindable candidate throws `ClientListenersError`. Child async work is strand-serialized. Tests verify same-port operation and rollback/release after partial bind.

Related: [[Client Join and Recovery]], [[Configuration]].

