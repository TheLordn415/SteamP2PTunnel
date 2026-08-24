---
title: CLI and Configuration
component: CLI and Configuration
type: component
layer: boundary
responsibility: Validate argv, JSON settings and executable-relative runtime paths
status: active
critical: true
tags: [project/steam-network-lobby, component/configuration]
---

# CLI and Configuration

## Location

`cli.hpp/cpp`, `config.hpp/cpp`, `runtime_paths.hpp/cpp`, `config/config.example.json`.

## Public API

`parse_cli()`, `parse_config()`, `load_config()`, `create_default_config_if_missing()`, `validate_config()`, `resolve_runtime_paths()` plus `CliOptions`, `AppConfig`, `ConnectionType` helpers.

## Responsibilities/input/output

Accepts argv, JSON text/files and executable path; outputs typed validated values. Side effect is creating missing config without parent creation or overwrite. It does not initialize networking.

## Dependencies / used by

CLI11, nlohmann/json, Asio address parser and Windows `GetModuleFileNameW`. [[Application]] is the runtime consumer; [[TunnelProtocol]], [[ClientListeners]] and [[TunnelSession]] use typed connection settings/helpers.

## State/lifecycle

Stateless functions; no global mutable state. `CliHelp` and boundary-specific exceptions carry parse outcomes.

## Error handling

Strict allowlist rejects unknown config keys. Validation rejects non-loopback Client bind, non-unicast target literals, invalid capacities/timeouts/levels and Spacewar identity changes. CLI Range checks ports and nonzero Lobby ID.

## Related

Full matrix: [[Configuration]]. Startup order: [[Application Startup and Shutdown]]. Known heartbeat invariant gap: [[Technical Debt#TD-01 — Idle timeout can preempt heartbeat]].

