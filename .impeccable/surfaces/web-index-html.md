---
version: 1
slug: "web-index-html"
primary_target: "web/index.html"
related_targets: ["web/styles.css","web/app.js"]
---

Scope: browser control application. Mode: Operate. The user approved the Steam palette, mode selection, short Host setup, Client join form, lobby status, and modal settings in the implementation plan.

## Direction contract
THESIS: A local game-session tool that makes the Host target and Client connection address immediately actionable. Prioritize setup and real connection state over a dashboard of decorative metrics.
OWN-WORLD: Steam navy #171a21 shell, blue-gray #1b2838 work areas, #66c0f4 interaction, and `ink` from `DESIGN.md` for primary text. Segoe UI text, tabular numeric measurements, compact familiar fields and tables.
STORY: Choose a role, supply a port or Lobby ID, connect, then copy the usable address. Keep settings in a protected modal while connection status remains visible.
FIRST VIEWPORT: Top bar with the supplied logo, product name, Steam identity, named flag selector, Logs and Settings. A centered role chooser leads to a narrow setup form. The lobby expands to a wide participant table beneath copyable Lobby ID and endpoint strips. Logs opens a wide, keyboard-accessible modal with a bounded live text viewport and full-file copy/save actions; at 390 px it fills the available screen.
FORM: The user-pinned flow overrides the structural roll. Code-led working application, seed:666ab245d4daeb25. Signature interaction: a three-node local/Steam/peer connection path resolves once into its connected state; polling preserves controls and focus.
FINISH: unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance

## Figma reference

The fresh Figma file reconstructs `Steam P2P Tunnel.fig` and its PNG preview as editable layers, preserving the Steam palette, geometry, and assets. It uses Inter and Roboto Mono as substitutes for Segoe UI and Consolas in Figma. The browser uses the fonts specified in `DESIGN.md`. [Editable design](https://www.figma.com/design/HyeIn1coIRk6hU9D1FaDPD) · [Clickable prototype](https://www.figma.com/proto/HyeIn1coIRk6hU9D1FaDPD?node-id=2-38)

## Browser flow

- A view change gets a 160ms entrance that respects reduced motion. Focus moves to the new heading when no dialog is open. Back from Host or Client setup restores focus to the chosen role card.
- Setup validation puts a localized message under each invalid field, focuses the first error, and clears the message on correction. A pending submission keeps the submit button focusable and blocks repeat requests.
- Settings opens with Basic selected and focused. Selecting a tab resets the panel to the top.
- Creating or joining a lobby offers Cancel. Shutdown shows a localized tunnel-closing message while it finishes.
