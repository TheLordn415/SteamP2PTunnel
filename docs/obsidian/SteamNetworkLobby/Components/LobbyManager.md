---
title: LobbyManager
component: LobbyManager
type: integration
layer: steam-infrastructure
responsibility: Create, join, validate and observe one Steam Lobby
status: active
critical: true
tags: [project/steam-network-lobby, component/steam]
---

# LobbyManager

## Location/purpose

`lobby_manager.hpp/cpp`; owns one active Steam Lobby and the callback/result objects for create/join/membership/chat.

## Public API

Create/join/leave/invite; enumerate/check members and owner; read/write project metadata; install membership/kick handlers; send owner-authorized leave request. Pure helpers validate metadata, classify membership/ownership and encode kick messages.

## Dependencies / used by

Global Steam Matchmaking/Friends/User interfaces. [[Application]] creates and calls it on main thread. Lobby metadata is consumed by [[Client Join and Recovery]] and session nonce flows.

## State/lifecycle

Stores active Lobby ID, pending metadata, completion/membership/kick handlers, two `CCallResult` and two manual callbacks. Destructor unregisters, cancels active calls and leaves Lobby.

## Metadata

Eight string fields: project ID, wire protocol, application version, tunnel type, Host SteamID, session status, nonce and max clients. Client validates all security/compatibility fields; status text is read but not trusted for control.

## Error handling

Steam create/join failures return error strings through completion; metadata parse/write can throw/fail. A local departure clears `lobby_id_` before notifying Application. Chat kick is accepted only from current owner and only for the local non-owner target.

## Thread/async behavior

Steam callback objects are pumped from [[SteamRuntime]] on main thread; class has no mutex and relies on that serialization.

## Limitations/risks

Steam has no direct forced Lobby-member removal; kick is cooperative chat notification plus Host P2P deny-list. `set_session_status()` exists but Application never calls it. Related: [[Host Lifecycle]], [[Status and Kick Flow]], [[Technical Debt]].

