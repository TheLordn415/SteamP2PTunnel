---
title: Configuration
type: reference
status: active
tags: [project/steam-network-lobby, documentation/configuration]
---

# Configuration

Primary evidence: `include/steam_tunnel/config.hpp::AppConfig`, `src/config.cpp`, `src/cli.cpp`, `src/runtime_paths.cpp`.

## Runtime files and paths

- Default `config.json`, `steam_appid.txt` and `web/` resolve relative to the executable (`resolve_runtime_paths()`).
- Explicit `--config PATH` is retained as supplied; a relative path is therefore relative to process working directory.
- Missing config is created with all 19 keys; parent directories are not created; existing files are never overwritten.
- Logs are different: `initialize_logging()` defaults to `logs/` relative to the current working directory.

## JSON settings

| Setting | Default | Required | Validation / consumer |
| --- | ---: | --- | --- |
| `steam_app_id` | `480` | optional | must be 480; `SteamRuntime` |
| `expected_project_id` | `steam-network-lobby` | optional | fixed exact value; Lobby metadata validation |
| `lobby_type` | `friends_only` | optional | fixed exact value; creation is hardcoded FriendsOnly |
| `connection_type` | `TCP` | optional | exact `TCP`/`UDP`/`BOTH`; sessions/listeners/metadata |
| `target_host` | `127.0.0.1` | optional | nonempty, no whitespace/control, no unspecified/multicast/broadcast literal; Host TCP/UDP |
| `target_port` | `25565` | optional | 1..65535; Host TCP/UDP |
| `client_bind_host` | `127.0.0.1` | optional | fixed loopback; Client listeners |
| `client_port_range_start` | `25566` | optional | nonzero and ≤ end |
| `client_port_range_end` | `25600` | optional | ≥ start |
| `max_clients` | `8` | optional | 1..8; Lobby capacity and P2P authorization |
| `steam_virtual_port` | `0` | optional | uint16; P2P listener/connect |
| `pop_fallback_attempts` | `3` | optional | 1..10; forced SDR POP attempts |
| `handshake_timeout_seconds` | `10` | optional | >0; session/TCP open and target connect |
| `idle_timeout_seconds` | `60` | optional | ≥ handshake; peer idle and Client UDP association |
| `send_queue_limit_bytes` | `4194304` | optional | ≥32768; Steam reliable and local TCP write queues |
| `status_page_enabled` | `true` | optional | starts local HTTP server |
| `status_page_port` | `8080` | optional | 1..65535; exact loopback port |
| `auto_open_status_page` | `true` | optional | browser open once after Host create/Client validate |
| `log_level` | `info` | optional | trace/debug/info/warning/error/critical |

Unknown keys and wrong JSON types fail before network initialization.

> [!danger] Accepted but unsafe combination
> Validation allows `idle_timeout_seconds <= 15`, while heartbeat is a hardcoded 15 seconds and idle termination is checked before ping emission. Quiet sessions therefore close before heartbeat can preserve them. См. [[Technical Debt#TD-01 — Idle timeout can preempt heartbeat]].

## CLI overrides

- common: `--config PATH` before or after subcommand;
- Host: `--target-host`, `--target-port` override loaded config and are revalidated;
- Client: `--lobby`, `--local-port` (single exact TCP/UDP number);
- `+connect_lobby ID` rewrites to `client --lobby ID` only when it is the complete launch form.

There are no environment variables used by runtime application code.

## Build environment

- `VCPKG_ROOT` — consumed by `build.bat` only;
- `STEAMWORKS_SDK_PATH` — accepted as CMake cache value and environment fallback by `FindSteamworks.cmake`;
- `STEAM_TUNNEL_BUILD_TESTS` — CMake option, default ON;
- `VCPKG_TARGET_TRIPLET=x64-windows-static` used by build instructions/script.

Связано: [[CLI and Configuration]], [[Setup and Execution]].

