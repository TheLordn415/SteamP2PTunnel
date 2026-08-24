---
title: TCP Infrastructure
component: TCP Infrastructure
type: component
layer: local-network
responsibility: Accept Client loopback TCP streams and connect Host target TCP endpoints
status: active
critical: false
tags: [project/steam-network-lobby, component/network]
---

# TCP Infrastructure

## Components/location

- `TcpServer` in `tcp_server.hpp/cpp` — loopback acceptor for Client.
- `TcpConnector` in `tcp_connector.hpp/cpp` — one-shot Host DNS/connect with timeout.

## Public APIs

`TcpServer::start/stop/port/running`; `TcpConnector::connect/cancel` returning `TcpConnectResult` exactly once.

## Dependencies / used by

Standalone Asio. [[ClientListeners]] owns TcpServer. [[TunnelSession]] directly constructs TcpConnector per Host TCP open.

## State/lifecycle

Each object has its own strand. TcpServer scans range or exact override, disables address reuse, loops accepts and exposes atomic running/port. TcpConnector owns resolver, socket and timer, is single-use and moves successful socket to result.

## Error handling

TcpServer rejects non-127.0.0.1, invalid range and bind exhaustion. Accept errors except abort are silently retried. Connector timeout cancels resolve/socket; resolve/connect errors reach completion; duplicate completion is guarded.

## Runtime role

TcpServer only accepts; [[TunnelSession]] claims at most one socket. Host target connection is not attempted until `tcp_open`. See [[TCP Forwarding Flow]].

