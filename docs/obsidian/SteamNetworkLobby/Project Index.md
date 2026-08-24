---
title: SteamNetworkLobby — Project Index
aliases:
  - SteamNetworkLobby
  - Steam P2P Tunnel
type: index
status: active
tags:
  - project/steam-network-lobby
  - documentation/index
---

# SteamNetworkLobby

> [!abstract] Назначение
> **Steam P2P Tunnel 0.4.2** — Windows-консольное приложение, которое переносит TCP и/или UDP трафик между локальным клиентом и сервером Host через SteamNetworkingSockets. Steam Lobby отвечает за обнаружение и авторизацию участников; публичный IP и port forwarding не требуются.

## Быстрый маршрут по базе знаний

| Вопрос | Заметка |
| --- | --- |
| Что решает проект и каковы ограничения? | [[Overview]] |
| Как устроены слои и зависимости? | [[Architecture]] и [[Architecture.canvas]] |
| Где лежит конкретный код? | [[Project Structure]] |
| Какие есть подсистемы? | [[Components]] и ![[Project.base#All Components]] |
| Как приложение реально выполняется? | [[Runtime Flows]] |
| Как идут TCP, UDP и служебные данные? | [[Data Flow]] |
| Как собрать и запустить? | [[Setup and Execution]] |
| Какие параметры доступны? | [[Configuration]] |
| Как обрабатываются сбои? | [[Error Handling]] |
| Как устроены потоки и синхронизация? | [[Concurrency]] |
| Какие внешние системы задействованы? | [[External Integrations]] |
| Что и как тестируется? | [[Testing]] |
| Каковы границы безопасности? | [[Security]] |
| Где подтверждённые проблемы и риски? | [[Technical Debt]] |
| Как правильно расширять систему? | [[Extension Guide]] |
| Что означают внутренние термины? | [[Glossary]] |

## Технологии

- C++20, CMake 3.25+, MSVC, Windows 10/11 x64;
- standalone Asio — asynchronous TCP/UDP, DNS, timers, strands;
- Steamworks SDK — Steam API, Lobby, Overlay, SteamNetworkingSockets и SDR;
- CLI11, nlohmann/json, spdlog, Catch2;
- статический HTML/CSS/JavaScript для loopback status UI.

## Архитектура в одном абзаце

Архитектура смешанная: единый process-level orchestrator [[Application]] управляет Steam callbacks на главном потоке, Lobby и P2P lifecycle; два Asio-потока обслуживают локальные сокеты, таймеры и изолированные по peer объекты [[TunnelSession]]. [[SteamTransport]] является адаптером SteamNetworkingSockets, [[LobbyManager]] — адаптером Steam Matchmaking, а [[Status Subsystem]] публикует immutable snapshot через локальный HTTP. Это не Clean/Hexagonal Architecture: границы существуют, но композиция, политика reconnect и большая часть runtime state сосредоточены в `Application::Impl`.

## Entry points

- `src/main.cpp` — process entry point `main()`; вызывает `parse_cli()` и `Application::run()`.
- `host.bat` / `client.bat` — package-friendly wrappers, устанавливающие рабочую директорию рядом с executable.
- CLI-команды: `host`, `client`, `check-steam`, `version`; совместимый launch parameter `+connect_lobby` преобразуется в `client --lobby`.

См. [[CLI and Configuration]], [[Application Startup and Shutdown]].

## Критические компоненты

- [[Application]] — владение lifetimes и основной state machine процесса;
- [[SteamRuntime]] и [[LobbyManager]] — Steam identity, callbacks, Lobby membership и metadata;
- [[SteamTransport]] — P2P listener/connections/poll group;
- [[TunnelSession]] — session handshake, TCP/UDP channels, heartbeat и backpressure;
- [[TunnelProtocol]] — строгая wire validation;
- [[ClientListeners]], [[TCP Infrastructure]], [[UDP Forwarder]] — локальные и target sockets.

## Основные flows

- [[Application Startup and Shutdown]]
- [[Host Lifecycle]]
- [[Client Join and Recovery]]
- [[TCP Forwarding Flow]]
- [[UDP Forwarding Flow]]
- [[Status and Kick Flow]]

## Проверенное состояние на 2026-08-24

Изучены все 75 version-controlled файлов проекта; generated/build/vendor каталоги исключены из анализа. Запуск `ctest --test-dir build -C Release --output-on-failure` завершился: **92/92 passed** (58 unit, 32 integration, 2 smoke). Реальный Steam/Overlay/SDR сценарий автоматически не выполнялся и остаётся ручной проверкой — см. [[Testing]].

> [!warning] Главные риски
> При `idle_timeout_seconds <= 15` тихая активная сессия завершается до отправки heartbeat; `Application::Impl` является 1400-строчным orchestration/god-object кандидатом; Steam callbacks и реальный SDR не покрыты автоматическими тестами; проект не имеет CI/CD-конфигурации. Подробности и severity: [[Technical Debt]].

