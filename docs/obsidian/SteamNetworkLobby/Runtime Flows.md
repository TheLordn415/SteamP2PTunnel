---
title: Runtime Flows
type: index
status: active
tags:
  - project/steam-network-lobby
  - documentation/flows
---

# Runtime Flows

## Основные сценарии

1. [[Application Startup and Shutdown]] — argv → config → Steam → threads → main loop → teardown.
2. [[Host Lifecycle]] — nonce/Lobby → listener → peer authorization → Host session.
3. [[Client Join and Recovery]] — invitation/manual ID → metadata validation → P2P → local listeners → retry/POP fallback.
4. [[TCP Forwarding Flow]] — local accept → channel open → target connect → bidirectional bytes/backpressure.
5. [[UDP Forwarding Flow]] — local sender association → one datagram/one unreliable frame → target and reply.
6. [[Status and Kick Flow]] — immutable snapshot → loopback HTTP/UI → main-thread authorization/kick.

## Main loop order

`Application::Impl::main_loop()` каждые 10 ms выполняет:

```text
SteamAPI_RunCallbacks
→ open status page request
→ kick queue
→ transport-close queue
→ Client-ready queue
→ Lobby ownership health
→ normal reconnect
→ forced POP fallback
→ status snapshot (1 s)
→ console Lobby ID input
→ sleep 10 ms
```

Входящие P2P-сообщения читает отдельный поток, до 256 за проход. Он передаёт кадры напрямую в strand соответствующей сессии. Изменения лобби и закрытие транспорта выполняет главный поток. Модель подробнее в [[Concurrency]].

