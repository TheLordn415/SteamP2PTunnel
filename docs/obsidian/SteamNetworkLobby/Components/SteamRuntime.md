---
title: SteamRuntime
component: SteamRuntime
type: integration
layer: steam-infrastructure
responsibility: Own SteamAPI lifetime, local identity and invitation callback
status: active
critical: true
tags: [project/steam-network-lobby, component/steam]
---

# SteamRuntime

## Purpose/location

RAII boundary for process-wide Steamworks Client API. `include/steam_tunnel/steam_runtime.hpp`, `src/steam_runtime.cpp`.

## Public API

Constructor validates AppID file and initializes Steam; `run_callbacks()`, `current_user_id()`, `app_id()`, `persona_name()`, `user_label()`, `set_lobby_join_handler()`.

## Dependencies / used by

Global Steamworks functions/interfaces and filesystem. Owned by [[Application]] and required before [[LobbyManager]]/[[SteamTransport]].

## State/lifecycle

Stores initialized flag, AppID, current SteamID, invitation handler and manual `GameLobbyJoinRequested_t` callback. Constructor calls `SteamAPI_Init`, validates required interfaces/logon/identity, initializes relay access and registers callback. Destructor unregisters and calls `SteamAPI_Shutdown`.

## Inputs/outputs/side effects

Reads executable-relative `steam_appid.txt`; queries the local Steam client; returns sanitized persona labels; invitation callback yields Lobby ID to Application.

## Error handling and thread behavior

Any partial constructor failure shuts Steam API down. `run_callbacks()` must be invoked by the main thread convention every main-loop iteration. Persona control characters are replaced with `?`.

## Failure modes

Missing/wrong AppID file, Steam unavailable/not logged in, AppID mismatch, missing interfaces/invalid SteamID. No retry occurs inside this component.

Related: [[External Integrations]], [[Client Join and Recovery]], [[Security]].

