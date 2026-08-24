---
title: Overview
type: overview
status: active
tags:
  - project/steam-network-lobby
  - documentation/overview
---

# Overview

## Решаемая проблема

Проект позволяет друзьям подключаться к локальному TCP/UDP серверу Host через Steam P2P без публичного IP и настройки роутера. Host публикует Friends Only Lobby, Client входит по Overlay invitation или известному Lobby ID, после чего приложение создаёт отдельное Steam P2P соединение и локальный loopback endpoint.

Фактический пользовательский маршрут описан в `README.md`, но runtime подтверждён `src/application.cpp`: `Application::Impl::start_host()`, `request_client_join()`, `start_client_connection()` и `start_client_listeners()`.

## Возможности

- режимы TCP, UDP и BOTH на одном target `host:port`;
- до восьми Clients, отдельный [[TunnelSession]] на Steam peer;
- session handshake по exact application version, connection type и 128-bit nonce;
- один повторно используемый TCP channel и один привязанный к локальному sender UDP endpoint на Client;
- 3 автоматических reconnect с задержками 1/2/4 секунды, затем до `pop_fallback_attempts` принудительных SDR POP попыток;
- loopback status UI с JSON snapshot, ping/quality/traffic/queue metrics и Host kick control;
- file + stderr logging и throttling повторяющихся UDP errors.

## Основной workflow

```text
Host target server
← TCP/UDP sockets ← Host TunnelSession ← Steam P2P → Client TunnelSession
                                      → Client loopback TCP/UDP endpoint → local game/app
```

Steam Lobby переносит metadata и membership/control events, но не пользовательский tunnel payload. Payload идёт через SteamNetworkingSockets. Подробнее: [[Data Flow]], [[Host Lifecycle]], [[Client Join and Recovery]].

## Ограничения

- только Windows x64; CMake останавливается на non-Windows (`CMakeLists.txt`);
- прототип фиксирован на Spacewar AppID 480 и `friends_only` Lobby;
- приложение нужно вручную запустить на обеих сторонах до invitation flow;
- Client: максимум один активный TCP stream и один UDP sender association;
- один общий target port для TCP и UDP;
- нет публичного Lobby discovery, GUI-приложения, Windows service, persistence/database/cache;
- UDP не гарантирует delivery/order и намеренно использует `UnreliableNoDelay`;
- автоматические тесты не заменяют реальный двухаккаунтный Steam test.

## Что отсутствует

В проекте нет backend/frontend разделения, базы данных, миграций, task queue, контейнеризации, Docker, CI/CD pipeline или cloud API. Web-каталог — только встроенная локальная страница диагностики, обслуживаемая тем же executable. См. [[Project Structure]].

## Источники истины

1. production-код `src/` и API-контракты `include/steam_tunnel/`;
2. тесты `tests/`;
3. build manifests;
4. `README.md`;
5. `steam_p2p_tunnel_cpp_tz.md` — исходное ТЗ, местами устаревшее.

> [!warning] Расхождение документации
> ТЗ описывает более ранний protocol layout/version, тогда как код и README 0.4.2 реализуют wire protocol **2** с 10-byte header и отдельными session/TCP/UDP frames. В этой базе знаний используется фактический код: `TunnelProtocol::version == 2` в `include/steam_tunnel/tunnel_protocol.hpp`.

Связано: [[Architecture]], [[Glossary]], [[Technical Debt]].

