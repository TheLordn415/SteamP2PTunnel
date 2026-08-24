---
title: Application Startup and Shutdown
type: flow
status: active
tags: [project/steam-network-lobby, flow/lifecycle]
---

# Application Startup and Shutdown

## Entry chain

```text
main(argc, argv)
→ parse_cli()
→ Application::Application()
→ Application::run()
→ Application::Impl::run()
```

Source: `src/main.cpp::main`, `src/cli.cpp::parse_cli`, `src/application.cpp::Application::Impl::run`.

## Startup sequence

```mermaid
sequenceDiagram
    participant Main as main
    participant App as Application::Impl
    participant Config as Config/RuntimePaths
    participant Steam as SteamRuntime
    participant Infra as Lobby + Transport + Status
    participant IO as 2 Asio threads
    Main->>App: run(CliOptions)
    App->>Config: resolve paths, create/load/validate
    App->>App: initialize_logging
    App->>Steam: validate AppID, SteamAPI_Init
    alt check-steam
        App-->>Main: print identity, shutdown, 0
    else host/client
        App->>Infra: construct and configure callbacks
        App->>Infra: publish initial snapshot/start HTTP
        App->>IO: work guard + 2 jthreads
        App->>App: start_host or start_client
        App->>App: main_loop
    end
```

`version` returns before config/Steam. Config is created before logging/Steam. Status server starts before mode operation; if its enabled assets/port fail, the tunnel does not start.

## Main loop termination sources

- Ctrl+C/Break/console close sets atomic stop flag;
- fatal Lobby ownership/membership failure;
- I/O thread exception captured in `async_error_`;
- unhandled main-thread subsystem exception;
- Client kick/Host departure;
- unrecoverable P2P/POP failure.

## Shutdown order

`shutdown()` is idempotent:

```text
set stop
→ stop status server and Client listeners
→ post stop to every TunnelSession
→ SteamTransport::shutdown (close connections/listener/poll group)
→ LobbyManager::leave_lobby
→ reset work guard, stop io_context, join jthreads
→ destroy sessions/status/listeners
→ destroy Transport, Lobby, SteamRuntime
→ remove signal handler
→ log stopped, spdlog::shutdown
```

The order preserves SteamRuntime until Steam-backed wrappers are gone. Related: [[Application]], [[Concurrency]], [[Error Handling]].

