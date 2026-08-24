---
title: Security
type: assessment
status: active
tags: [project/steam-network-lobby, documentation/security]
---

# Security

## Trust model

Steam authenticates user identities and protects the P2P transport. Project-level authorization additionally requires current Lobby membership, non-self identity, capacity and absence from the in-memory kicked deny-list. Client verifies exact project ID, protocol/application version, tunnel type, owner and valid session nonce before P2P.

## Network exposure

- Client TCP/UDP and status HTTP bind strictly to `127.0.0.1`.
- Host target address is configurable but is an outbound connection only.
- No project HTTP/P2P port is opened publicly on the router.
- Status server has an allowlist of routes, 8 KiB header buffer, 1 MiB startup asset cap, no directory traversal and restrictive CSP/security headers.

## Protocol defenses

- fixed protocol version and network-byte-order header;
- strict frame type/channel/payload length validation before dispatch;
- max 64 KiB incoming payload, max 32 KiB TCP data and 65,507-byte UDP datagram;
- UTF-8 and max 1 KiB validation for text messages;
- reliable queue and TCP write queue limits;
- cryptographically random 128-bit nonce from BCrypt.

## Important boundaries

The nonce is not confidential because it is stored in Lobby metadata; it provides session binding, not secrecy. Steam transport supplies encryption/authentication properties outside this codebase. The application stores no credentials, password, cookie or API key.

## Local status control

Kick POST requires loopback binding, a loopback `Host` header, custom control header, Host-mode snapshot and a kickable current member. Browser cross-origin custom headers trigger preflight, which the server does not permit. However, this is not strong local authentication: any arbitrary local process can construct the request and kick a participant. Severity is moderate because the attacker already executes locally and cannot expose the tunnel remotely through this route.

## Privacy/logging

SteamIDs, persona names, Lobby IDs, P2P/relay diagnostics and target endpoint can be written to stderr/file or exposed to the local browser. Logs have no rotation/retention policy; trace can grow quickly. Treat logs as local operational data.

## Unverified external properties

Real Steamworks SDK version, relay security behavior and licensing are external. No security audit, fuzzing or real adversarial Steam test is present. См. [[Testing]] и [[Technical Debt]].

