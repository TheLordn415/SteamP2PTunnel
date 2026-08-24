---
title: TunnelProtocol
component: TunnelProtocol
type: component
layer: core
responsibility: Serialize, deserialize and validate wire protocol version 2
status: active
critical: true
tags: [project/steam-network-lobby, component/protocol]
---

# TunnelProtocol

## Location/public API

`tunnel_protocol.hpp/cpp`; static `TunnelProtocol` codec plus `Frame`, request/result/close/error value types.

## Wire format

10-byte big-endian header: version u8, type u8, channel u32, payload length u32. Protocol version is 2. Types: session open/response, TCP open/response/data/close, UDP datagram, ping/pong, error.

## Invariants

- session control uses channel 0;
- TCP channel must be nonzero;
- UDP channel is exactly 1;
- incoming payload ≤64 KiB; TCP data 1..32 KiB; UDP 0..65,507 bytes;
- text result/close/error is code u16 + length u16 + valid UTF-8 ≤1024 bytes;
- session open is exactly 23 bytes: semantic version, connection type, 16-byte nonce.

## Dependencies / used by

Depends only on typed `ConnectionType` and standard containers. Used by [[TunnelSession]], [[UDP Forwarder]], config queue validation and protocol tests.

## State/lifecycle/side effects

Stateless and synchronous; only allocates owned byte vectors. Malformed input throws `ProtocolError` before session dispatch.

## Compatibility

Exact wire version and full application version are required by higher-level handshake, so rolling/mixed-version compatibility is not provided. Original TЗ differs; code is authoritative. See [[Overview#Источники истины]].

Related: [[TCP Forwarding Flow]], [[UDP Forwarding Flow]], [[Security]].

