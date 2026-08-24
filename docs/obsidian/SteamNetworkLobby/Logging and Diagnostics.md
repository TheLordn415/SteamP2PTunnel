---
title: Logging and Diagnostics
component: Logging and Diagnostics
type: component
layer: observability
responsibility: Structured stderr/file logging and repeated UDP error throttling
status: active
critical: false
tags: [project/steam-network-lobby, component/observability]
---

# Logging and Diagnostics

## Purpose

Provide process-wide spdlog sinks plus peer-scoped semantic event routing without flooding normal logs with UDP traffic/errors.

## Location and API

- `src/logging.cpp`: `initialize_logging()`, `shutdown_logging()`;
- `src/session_event_logger.cpp`: `SessionEventLogger::log()`;
- `src/repeated_event_throttle.cpp`: `RepeatedEventThrottle::observe()`.

## Dependencies and users

spdlog, filesystem/date APIs and [[TunnelSession]] state/event enums. [[Application]] initializes/shuts the global logger and constructs one mutable SessionEventLogger capture per session.

## State/lifecycle

Global default logger has a thread-safe colored stderr sink and dated file sink. Per-session logger stores peer label and a non-thread-safe throttle; its callback is serialized by that session's strand. Throttle maps exact error strings to last emission/suppressed count.

## Behavior

- configured level is strict enum;
- warning+ flushes immediately;
- lifecycle → info; UDP success → trace; UDP runtime failure → warning at most once per 30 s per identical string;
- file path defaults to working-directory `logs/steam-tunnel-YYYY-MM-DD.log`;
- no rotation/retention/size cap.

## Errors/concurrency

Log directory/file/date failure aborts startup. spdlog sinks are `_mt`. RepeatedEventThrottle requires external serialization, which TunnelSession provides.

Related: [[Error Handling]], [[Configuration]], [[Technical Debt]].

