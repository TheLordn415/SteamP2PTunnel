---
title: TunnelSession
component: TunnelSession
type: component
layer: core
responsibility: Bridge one Steam peer with session, TCP and UDP channel state machines
status: active
critical: true
tags: [project/steam-network-lobby, component/session]
---

# TunnelSession

## Purpose/location

`tunnel_session.hpp/cpp`; one instance per P2P connection/remote SteamID, with Host or Client role.

## Public API

`start()`, Client socket attach, local UDP receive/drop, wire-message receive, transport disconnect, stop, atomic state/channel/statistics snapshots.

## Dependencies / used by

Directly uses Asio, [[TunnelProtocol]], [[TCP Infrastructure|TcpConnector]] and [[UDP Forwarder]]. Steam send/pending/close and Client UDP delivery are callback-injected by [[Application]], allowing a test transport.

## State and lifecycle

All mutable channel state, sockets, timers and queues live on a private strand. Atomics expose `SessionState`, peer/channel flags and counters. Client sends session_open; Host validates exact version/type/nonce and optionally prepares UDP target before success. Ready callback lets Application start Client listeners only after handshake.

## TCP behavior

Single active channel. Client claims socket and sends `tcp_open`; Host connects target; data aggregates up to 2 ms/32 KiB. Steam reliable queue pauses reads at 75%, resumes at 50%, closes channel at limit. Incoming frames queue bounded local writes. Close/error clears only stream resources, permitting another stream and preserving UDP.

## UDP behavior

One datagram maps to one unreliable frame. Drops are counters, not fatal. Host owns connected target forwarder; Client delegates replies to ClientListeners. UDP socket error sets channel error but does not close TCP.

## Health/error/shutdown

Handshake/TCP open timeout share a timer. Health runs every second; ping at 15 s of inbound silence and terminate at configured idle. Protocol violations send an error and request transport close. `terminate()` cancels stream/UDP/health resources and calls close callback at most once by stopped-state guard.

## Risks

Second-largest complexity hotspot; multiple state machines and direct adapter construction complicate extension. Heartbeat timeout invariant bug: [[Technical Debt#TD-01 — Idle timeout can preempt heartbeat]].

Related flows: [[TCP Forwarding Flow]], [[UDP Forwarding Flow]].

