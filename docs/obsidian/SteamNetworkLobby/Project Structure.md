---
title: Project Structure
type: reference
status: active
tags:
  - project/steam-network-lobby
  - documentation/structure
---

# Project Structure

```text
SteamNetworkLobby/
├── CMakeLists.txt                 build graph, install package, test registration
├── vcpkg.json                    pinned vcpkg dependency manifest
├── build.bat                     configure → build → test → install dist
├── host.bat / client.bat         packaged launch wrappers
├── config/
│   ├── config.example.json       complete runtime configuration example
│   └── steam_appid.txt           development AppID 480
├── cmake/
│   ├── FindSteamworks.cmake      SDK discovery and imported target
│   └── version.hpp.in            generated semantic version constants
├── include/steam_tunnel/         public contracts and state types
├── src/                          all production implementation
├── web/                          embedded loopback status UI assets
├── tests/                        Catch2 unit/integration tests
├── README.md                     project overview and quick start
├── USER-GUIDE.md                 browser user guide in English and Russian
├── DEVELOPER-GUIDE.md            build, configuration and protocol reference
├── steam_p2p_tunnel_cpp_tz.md    original technical specification
└── LICENSES.txt                  third-party notices
```

## Production implementation

| File | Responsibility |
| --- | --- |
| `src/main.cpp` | process entry point and exit-code mapping |
| `src/application.cpp` | composition root, main loop, modes, reconnect, status snapshot, shutdown |
| `src/cli.cpp`, `src/config.cpp`, `src/runtime_paths.cpp` | input/config/path boundary |
| `src/steam_runtime.cpp` | SteamAPI lifetime, identity and invitation callback |
| `src/lobby_manager.cpp` | Lobby create/join/metadata/membership/kick chat message |
| `src/steam_transport.cpp` | SteamNetworkingSockets listener, connections, message polling, SDR metrics |
| `src/tunnel_protocol.cpp` | frame codec and validation |
| `src/tunnel_session.cpp` | peer/session/TCP/UDP state machine |
| `src/client_listeners.cpp` | atomic TCP/UDP bind on Client |
| `src/tcp_server.cpp`, `src/tcp_connector.cpp` | local acceptor and Host target connector |
| `src/udp_forwarder.cpp` | Client endpoint association and Host connected UDP socket |
| `src/status_snapshot.cpp`, `src/status_http_server.cpp`, `src/status_page_opener.cpp` | browser diagnostics |
| `src/logging.cpp`, `src/session_event_logger.cpp`, `src/repeated_event_throttle.cpp` | observability |
| `src/session_nonce.cpp` | BCrypt nonce generation/hex codec |

Headers mirror these files and expose the public contracts. `application.hpp` deliberately hides the 1400-line implementation behind PImpl.

## Build targets

`CMakeLists.txt` defines:

- `steam_tunnel_core` — platform/network/protocol/status/config code excluding direct Steam runtime objects;
- `steam_tunnel_steam` — `LobbyManager`, `SteamRuntime`, `SteamTransport`, linked to Steamworks;
- `steam-tunnel` — `main`, `Application`, logging;
- `steam_tunnel_unit_tests` — 58 discovered test cases;
- `steam_tunnel_integration_tests` — 32 discovered test cases;
- two executable smoke tests: `version`, `--help`.

## Ignored/non-source directories

`.git`, `build`, `dist`, `steamworks_sdk`, `vcpkg_installed`, `logs`, IDE state and generated `version.hpp` were not treated as source. Their manifests and build rules were inspected where relevant. There are no CI, Docker, migration, schema or package-manager files beyond CMake/vcpkg.

Связано: [[Dependencies]], [[Setup and Execution]], [[Components]].

