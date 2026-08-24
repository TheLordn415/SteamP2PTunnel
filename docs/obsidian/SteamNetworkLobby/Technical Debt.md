---
title: Technical Debt
type: assessment
status: active
tags: [project/steam-network-lobby, documentation/technical-debt]
---

# Technical Debt

Severity: Critical / High / Medium / Low. **Confirmed** means directly demonstrable from code; **Potential** requires runtime/load/security validation.

## Confirmed issues

### TD-01 — Idle timeout can preempt heartbeat

- **Location:** `src/tunnel_session.cpp`, constants `heartbeat_interval=15s`; `schedule_health_check()`; `src/config.cpp::validate_config()`.
- **Problem:** config accepts `idle_timeout_seconds` equal to handshake timeout and does not require it to exceed 15 s. Health check tests idle termination before sending ping. A quiet session with idle timeout ≤15 s closes before heartbeat.
- **Why it matters:** a documented valid configuration deterministically destabilizes otherwise healthy quiet tunnels.
- **Severity:** High.
- **Suggested direction:** enforce a safe relationship or derive heartbeat from idle timeout; add boundary tests.

### TD-02 — Application orchestration is a god-object candidate

- **Location:** `src/application.cpp`, `Application::Impl` (~1400 lines, 25+ runtime fields).
- **Problem:** composition, main loop, status projection, Steam/Lobby policies, reconnect/POP algorithm, console input, kick, sessions and shutdown live in one class.
- **Why it matters:** high change coupling and difficult isolated testing; most critical recovery paths are only reachable through this object.
- **Severity:** High.
- **Suggested direction:** extract lifecycle/controller, Client connection recovery policy, Host session registry and status projection behind explicit ports.

### TD-03 — Real Steam behavior lacks automated tests

- **Location:** `tests/steam_transport_tests.cpp`, `tests/lobby_metadata_tests.cpp`, CMake test graph.
- **Problem:** SteamTransport tests cover helper mappings only; Lobby tests cover pure functions; no SteamAPI/Lobby/P2P/SDR callback lifecycle is automated.
- **Why it matters:** the system's defining integration can regress while all 92 tests pass.
- **Severity:** High.
- **Suggested direction:** introduce Steam API adapter interfaces plus controlled contract tests; keep a documented two-account smoke suite.

### TD-04 — Original technical specification is stale

- **Location:** `steam_p2p_tunnel_cpp_tz.md` protocol/module sections versus `TunnelProtocol::version=2`, UDP/BOTH/status code and README 0.4.2.
- **Problem:** the specification describes an earlier protocol/layout and omits newer subsystems.
- **Why it matters:** a developer can implement against incompatible requirements.
- **Severity:** Medium.
- **Suggested direction:** mark historical scope/version explicitly or update it from code-backed docs.

### TD-05 — No CI/CD configuration

- **Location:** repository root; no `.github/workflows`, GitLab CI or equivalent.
- **Problem:** tests/build/package are only local `build.bat`/manual CMake workflows.
- **Why it matters:** regressions and packaging failures are not checked on each change.
- **Severity:** Medium.
- **Suggested direction:** add a Windows x64 CI job with pinned toolchain/SDK handling and unit/integration/smoke stages.

### TD-06 — Runtime path policy is inconsistent

- **Location:** `src/runtime_paths.cpp` versus `src/logging.cpp::initialize_logging()`.
- **Problem:** config/AppID/web are executable-relative, but `logs/` and an explicit relative `--config` are working-directory-relative. Batch wrappers hide the difference.
- **Why it matters:** direct launches from another directory scatter or fail to find expected operational files.
- **Severity:** Medium.
- **Suggested direction:** make the path policy explicit and return a log path from `RuntimePaths`.

### TD-07 — Dead/unused state and API

- **Location:** `LobbyManager::set_session_status()` is never called; `SteamTransport::ConnectionRecord::inbound` is never read; fixed `lobby_type` config is validated but creation is hardcoded.
- **Problem:** public/config surface suggests behavior that runtime does not use.
- **Why it matters:** increases mental load and creates misleading extension points.
- **Severity:** Low.
- **Suggested direction:** either wire them into explicit behavior with tests or remove/deprecate in a separate refactor.

### TD-08 — Some asynchronous failures are silent or lose detail

- **Location:** `TcpServer::accept_next()`, `StatusHttpServer`/`HttpSession` callbacks, `TunnelSession::begin_host_udp_prepare()` catch.
- **Problem:** accept/read/write errors may not be logged; a synchronous UDP preparation exception is replaced by generic `invalid_argument`.
- **Why it matters:** production diagnosis can lack the original failure cause.
- **Severity:** Medium.
- **Suggested direction:** centralize error callbacks with operation context and preserve exception text.

## Potential issues

### TD-P01 — Polling main loop overhead and latency

- **Location:** `Application::Impl::main_loop()` with 10 ms `sleep_for`.
- **Problem:** continuous wakeups and batch caps may behave poorly under many messages/control events.
- **Severity:** Low/Medium pending profiling.
- **Suggested direction:** profile CPU/latency; consider event/wakeup integration.

### TD-P02 — Local HTTP control is not authenticated

- **Location:** `StatusHttpServer::HttpSession::handle_post()`.
- **Problem:** any local process can reproduce required headers and submit a kick.
- **Severity:** Medium under an untrusted local-process threat model, otherwise Low.
- **Suggested direction:** optional per-run capability token or named local IPC with ACLs.

### TD-P03 — Posted cleanup may be skipped on global stop

- **Location:** component `stop()` methods post/dispatch cleanup; Application soon calls `io_context.stop()`.
- **Problem:** queued cleanup handlers may not execute, leaving final closure to destructors rather than normal state transitions.
- **Severity:** Low pending shutdown stress tests.
- **Suggested direction:** add deterministic shutdown barrier/drain phase.

### TD-P04 — Unbounded cross-thread close/ready queues

- **Location:** `pending_transport_closes_`, `pending_client_ready_` in `Application::Impl`.
- **Problem:** unlike kick queue, they have no explicit cap.
- **Severity:** Low/Medium pending hostile/load scenarios.
- **Suggested direction:** deduplicate/cap by connection and test burst behavior.

## Architectural risks

- Exact application-version equality and wire version make rolling upgrades impossible; mixed 0.4.x clients are intentionally rejected.
- Direct global Steamworks accessors make the external boundary hard to mock and couple lifecycle to one process/thread convention.
- [[TunnelSession]] combines multiple protocol state machines; adding multiple TCP channels or providers will multiply complexity.
- Steamworks SDK is not version-pinned in a repository manifest, reducing reproducibility even though vcpkg dependencies are pinned.
- Status schema and browser UI evolve together without a browser contract/e2e test.

Связано: [[Testing]], [[Security]], [[Extension Guide]].

