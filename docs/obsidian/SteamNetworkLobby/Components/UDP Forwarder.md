---
title: UDP Forwarder
component: UDP Forwarder
type: component
layer: local-network
responsibility: Forward Client loopback or Host target UDP datagrams with bounded in-flight work
status: active
critical: false
tags: [project/steam-network-lobby, component/network]
---

# UDP Forwarder

## Location/public API

`udp_forwarder.hpp/cpp`; `start_client()`, `start_host()`, `try_send()`, `stop()`, running/port/statistics.

## Roles

- **Client:** bind exact 127.0.0.1 port, remember first sender, reject other endpoints until idle timeout, send replies to remembered endpoint.
- **Host:** asynchronously resolve/connect UDP target, receive replies, and re-resolve after a later send if socket failed.

## Dependencies / used by

Asio and TunnelProtocol UDP max size. Owned by [[ClientListeners]] on Client and [[TunnelSession]] on Host.

## State/lifecycle

Private strand, resolver/socket, role, callbacks, target or Client endpoint, one `pending_send_`, fixed max receive buffer and atomic counters/flags. Destructor closes socket; explicit stop posts cancellation.

## Delivery/drop semantics

At most one async send slot is claimed. Oversize/stopped/no endpoint/busy slot returns `dropped`; no application queue is maintained. Successful calls copy the datagram into shared owned storage. Datagram boundaries and empty datagrams are preserved.

## Error handling

Initial Host resolve/connect reports ready error and rejects session open. Runtime socket failure closes socket and emits error; a future Host send may resolve again. Drops can notify TunnelSession counters. Errors are throttled by [[Logging and Diagnostics]].

Related: [[UDP Forwarding Flow]], [[Security]].

