---
title: Application
component: Application
type: component
layer: application
responsibility: Process composition, runtime orchestration and lifecycle policy
status: active
critical: true
tags: [project/steam-network-lobby, component/application]
---

# Application

## Purpose and location

Process-level composition root and orchestrator. Public PImpl wrapper: `include/steam_tunnel/application.hpp`; implementation: `src/application.cpp`, `Application::Impl`.

## Responsibilities

- resolve/load/create/revalidate config and apply Host CLI overrides;
- initialize logging and [[SteamRuntime]] in correct lifetime order;
- create [[LobbyManager]], [[SteamTransport]], status server and I/O pool;
- drive Host/Client modes and Steam callback main loop;
- own peer `sessions_`, Client listeners, reconnect/SDR fallback and kicked set;
- project live state into immutable [[Status Subsystem|StatusSnapshot]];
- bridge Asio callbacks to main-thread queues;
- idempotent shutdown and exit-code/fatal-error policy.

## Public API

`Application()`, destructor, `int run(const CliOptions&)`. One instance can run only once; copy/move disabled.

## Dependencies / used by

Depends on all main project subsystems, Asio, Windows console APIs, spdlog and generated version constants. Created only by `main()` in `src/main.cpp`.

## State and lifecycle

Owns process lifetime objects via unique/shared pointers, two jthreads, `io_context`, sessions map, nickname/kick caches, atomic status snapshot, reconnect timers/state and three cross-thread queues. `run()` supports lightweight `version`; other commands load config and initialize Steam. Destructor calls `shutdown()` defensively.

## Important methods

`configure_callbacks()`, `start_io_threads()`, `start_host()`, `request_client_join()`, `handle_transport_event()`, `make_session()`, `start_client_listeners()`, `schedule_client_reconnect()`, `begin_pop_fallback()`, `main_loop()`, `fail()`, `shutdown()`.

## Errors and concurrency

Main-thread exceptions unwind through `run()` after shutdown. I/O thread exceptions are captured into `async_error_`, set stop flag and become fatal in main loop. Mutable application state is main-thread-owned; callbacks from I/O use mutex-protected queues. See [[Concurrency]].

## Related configuration/components

Consumes every `AppConfig` field except behaviorally redundant `lobby_type`; see [[Configuration]]. Related flows: [[Application Startup and Shutdown]], [[Host Lifecycle]], [[Client Join and Recovery]].

## Risks

High fan-out and size make it the primary coupling/testability hotspot. See [[Technical Debt#TD-02 — Application orchestration is a god-object candidate]].

