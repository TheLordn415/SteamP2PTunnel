---
title: Setup and Execution
type: runbook
status: active
tags: [project/steam-network-lobby, documentation/setup]
---

# Setup and Execution

## Prerequisites

- Windows 10/11 x64;
- Visual Studio/MSVC with C++20;
- CMake ≥3.25;
- vcpkg;
- official Steamworks SDK;
- Steam client running and a logged-in user for runtime commands.

## Build

Preferred repository workflow:

```powershell
.\build.bat
```

It locates vcpkg, validates the Steamworks SDK, configures Release x64 with static dependencies, builds, runs tests, and installs to `dist/`. [Manual build commands](../../../DEVELOPER-GUIDE.md#сборка)

Steamworks SDK discovery order:

1. CMake `STEAMWORKS_SDK_PATH`;
2. environment `STEAMWORKS_SDK_PATH`;
3. ignored `steamworks_sdk/sdk`.

## Package contents

The package contains `steam-tunnel.exe`, `steam_api64.dll`, `steam_appid.txt`, the sample config, `web/`, batch wrappers, the README, the user guide, and component licenses. Keep the `web/` folder when using the browser interface.

## Runtime commands

```powershell
.\steam-tunnel.exe version
.\steam-tunnel.exe check-steam
.\steam-tunnel.exe host [--target-host HOST] [--target-port PORT] [--config PATH]
.\steam-tunnel.exe client [--lobby ID] [--local-port PORT] [--config PATH]
```

For packaged use, `host.bat` and `client.bat` are preferable because they change the working directory to the executable folder; this also keeps relative logs beside the package.

## Host

Start the target server first, then Host. Record the Lobby ID or use Steam Overlay invitation. Host stays in its 10 ms main loop until Ctrl+C or fatal lifecycle failure. Flow: [[Host Lifecycle]].

## Client

Start Client before accepting the invitation, or pass `--lobby`. After validated P2P/session handshake it prints the chosen loopback TCP/UDP endpoint. Point the local game/app to this address. Flow: [[Client Join and Recovery]].

## Shutdown

Ctrl+C sets an atomic flag; the main loop stops status/listeners/sessions/transport, leaves Lobby, stops Asio, joins its two threads, destroys Steam wrappers and flushes/shuts logging down. Exit codes: 0 success/help/version, 2 CLI error, 1 runtime/fatal error.

## Verification

```powershell
ctest --test-dir build -C Release --output-on-failure
```

On 2026-08-24, 92 of 92 tests passed. Real Steam verification requires two distinct accounts or sessions. [Manual testing checklist](../../../DEVELOPER-GUIDE.md#ручная-проверка) · [[Testing]]

