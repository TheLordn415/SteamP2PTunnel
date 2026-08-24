---
title: Client Join and Recovery
type: flow
status: active
tags: [project/steam-network-lobby, flow/client]
---

# Client Join and Recovery

## Join inputs

Invitation `GameLobbyJoinRequested_t`, `client --lobby ID`, interactive console ID or exact `+connect_lobby ID`. Duplicate/zero/join-while-active requests are ignored/rejected at boundary.

## Sequence

```mermaid
sequenceDiagram
    participant User
    participant App as Application
    participant Lobby as LobbyManager
    participant P2P as SteamTransport
    participant Session as Client TunnelSession
    participant Local as ClientListeners
    User->>App: invitation or Lobby ID
    App->>Lobby: JoinLobby
    Lobby-->>App: LobbyEnter
    App->>Lobby: metadata + owner + members
    App->>App: validate project/protocol/app/type/nonce/owner
    App->>P2P: ConnectP2P(owner)
    P2P-->>App: Connected
    App->>Session: create/start Client session
    Session->>Session: send session_open
    Session-->>App: ready callback after success
    App->>Local: bind enabled loopback protocols
    App-->>User: print selected endpoint
```

Source: `Application::start_client()`, `request_client_join()`, `start_client_connection()`, `create_client_session()`, `start_client_listeners()`.

## Metadata gate

Client requires exact `expected_project_id`, `TunnelProtocol::version`, full application version, configured tunnel type, valid host SteamID, 32-hex nonce, valid capacity and actual Lobby owner equality. It decodes nonce only after validation.

## Reconnect algorithm

On P2P disconnect, listeners are stopped so local traffic cannot enter a dead session:

```text
Lobby health valid?
→ automatic connect after 1 s
→ automatic connect after 2 s
→ automatic connect after 4 s
→ initialize/check SDR POP data (up to 10 s)
→ rank reachable POPs by direct ping
→ force up to pop_fallback_attempts candidates, 1 s apart
→ fatal failure
```

Every stage revalidates original Lobby ID, local membership and expected owner. Successful listener start resets retry/POP state and clears forced relay config.

## Fatal cases

Metadata mismatch, owner migration, local kick/departure, owner leaving, no POP candidate or exhausted fallback. Related: [[Error Handling]], [[SteamTransport]], [[Configuration]].

