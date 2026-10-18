# Product

Steam P2P Tunnel lets Windows users share a local TCP/UDP server with friends through SteamNetworkingSockets. Users run their own target server; this application forwards traffic and does not launch the game server.

## Platform

Local browser application backed by a Windows x64 C++20 executable, with a native system tray. Plain HTML, CSS, and JavaScript; no hosted assets, frontend framework, or additional runtime dependency. CLI commands remain supported.

## Users and outcome

Friends arranging a game session should create or join a lobby without a terminal or manual JSON editing. The Host provides a target port; a Client receives a copyable local connection address. Steam authenticates identities and delivers invitations through its own UI. AppID is fixed to 480; the executable must already be running to reliably receive invitations.

## Confirmed behavior

- Mode selection, short Host setup, Client Lobby ID input and invitation waiting, then a shared lobby status surface.
- Settings are a modal with Basic, Network, and Advanced sections and explicit Apply. Changes survive restarts; active Host network changes create a new lobby ID after confirmation.
- Automatic Steam routing or a manually selected local relay POP; no silent fallback from manual routing.
- English, Russian, and Ukrainian, initially chosen from browser preferences, with named flag icons.
- Closing the browser preserves forwarding. The tray reopens the interface and exits the program.
- The supplied logo identifies the browser, executable, and tray. A localized Logs modal reads the active file live; full-file copying and native Save As run independently of the tunnel.
- Dark Steam-inspired colors; familiar controls, readable diagnostics, restrained purposeful motion.

## Boundaries

Loopback management only. At most eight clients and one TCP stream plus one UDP endpoint per client. Real Steam connectivity requires separate-account manual acceptance tests and is not established by simulated browser fixtures.
