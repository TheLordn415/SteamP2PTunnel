---
name: Steam P2P Tunnel
description: A familiar Steam-dark interface for configuring and observing a local tunnel.
colors:
  bg: "#171a21"
  surface: "#1b2838"
  raised: "#243648"
  line: "#3b4d5e"
  ink: "#e0e7ed"
  muted: "#a7bacb"
  accent: "#66c0f4"
  accent-ink: "#102335"
  green: "#a4d374"
  red: "#ffb0a5"
  floating-surface: "#35516a"
  field-line: "#536b80"
typography:
  display:
    fontFamily: '"Segoe UI", system-ui, sans-serif'
    fontSize: "clamp(28px, 3.1vw, 40px)"
    fontWeight: 650
    lineHeight: 1.2
    letterSpacing: "-0.025em"
  headline:
    fontFamily: '"Segoe UI", system-ui, sans-serif'
    fontSize: "24px"
    fontWeight: 600
    lineHeight: 1.5
  title:
    fontFamily: '"Segoe UI", system-ui, sans-serif'
    fontSize: "21px"
    fontWeight: 600
    lineHeight: 1.3
  body:
    fontFamily: '"Segoe UI", system-ui, sans-serif'
    fontSize: "15px"
    fontWeight: 400
    lineHeight: 1.5
  label:
    fontFamily: '"Segoe UI", system-ui, sans-serif'
    fontSize: "14px"
    fontWeight: 500
    lineHeight: 1.5
  action:
    fontFamily: '"Segoe UI", system-ui, sans-serif'
    fontSize: "14px"
    fontWeight: 600
    lineHeight: 1.5
  supporting:
    fontFamily: '"Segoe UI", system-ui, sans-serif'
    fontSize: "13px"
    fontWeight: 400
    lineHeight: 1.55
  numeric:
    fontFamily: "Consolas, monospace"
    fontSize: "clamp(16px, 1.7vw, 21px)"
    fontWeight: 400
    lineHeight: 1.5
  log:
    fontFamily: "Consolas, monospace"
    fontSize: "13px"
    fontWeight: 400
    lineHeight: 1.65
rounded:
  control: "5px"
  quiet: "6px"
  floating: "8px"
  surface: "12px"
spacing:
  "8": "8px"
  "12": "12px"
  "16": "16px"
  "18": "18px"
  "20": "20px"
  "22": "22px"
  "24": "24px"
  "28": "28px"
  "30": "30px"
  "32": "32px"
components:
  button-primary:
    backgroundColor: "{colors.accent}"
    textColor: "{colors.accent-ink}"
    typography: "{typography.action}"
    rounded: "{rounded.control}"
    padding: "10px 19px"
  button-primary-hover:
    backgroundColor: "#91d4fa"
  button-secondary:
    backgroundColor: "#23384c"
    textColor: "{colors.ink}"
    typography: "{typography.action}"
    rounded: "{rounded.control}"
    padding: "10px 19px"
  button-secondary-hover:
    backgroundColor: "#304d65"
  button-quiet:
    backgroundColor: "transparent"
    textColor: "{colors.muted}"
    rounded: "{rounded.quiet}"
    padding: "9px 10px"
  button-quiet-hover:
    backgroundColor: "#2a3a4b"
    textColor: "{colors.ink}"
  field:
    backgroundColor: "#111c28"
    textColor: "{colors.ink}"
    rounded: "{rounded.control}"
    padding: "9px 12px"
    height: "44px"
  role-card:
    backgroundColor: "{colors.surface}"
    textColor: "{colors.ink}"
    rounded: "{rounded.surface}"
    padding: "28px"
  role-card-hover:
    backgroundColor: "#22364a"
  endpoint-strip:
    backgroundColor: "{colors.surface}"
    rounded: "{rounded.surface}"
    padding: "24px 28px"
  status-connected:
    textColor: "{colors.green}"
  status-disconnected:
    textColor: "{colors.red}"
  logs-dialog:
    backgroundColor: "{colors.surface}"
    textColor: "{colors.ink}"
    rounded: "{rounded.surface}"
    width: "1100px"
  logs-viewport:
    backgroundColor: "#111c28"
    textColor: "{colors.ink}"
    typography: "{typography.log}"
    rounded: "{rounded.control}"
    padding: "18px 20px"
---

# Design System: Steam P2P Tunnel

## Overview

**Creative North Star: "Steam-dark working interface"**

The approved Steam-inspired direction uses a navy shell, blue-gray work surfaces, cyan interaction, and familiar Windows text. It is calm and practical: the visual hierarchy makes a usable address, a setup action, and the current connection state easy to find. This name describes the approved world; no separate metaphor workshop was performed.

Work surfaces remain flat and compact, with enough internal space for labels, translated explanations, and readable diagnostics. Larger endpoint values and stable numeric columns give operational data its own hierarchy. Motion acknowledges an action or a real state change and respects reduced-motion preferences.

**Key Characteristics:**

- Navy tonal layers with cyan actions and focus.
- Segoe UI interface text and Consolas endpoint values and logs.
- Compact native controls, soft rectangular surfaces, and inline SVG icons.
- Explicit textual status alongside green or red state color.
- Responsive forms and a keyboard-accessible scrolling participant table.

## Colors

The palette follows the familiar Steam navy and cyan relationship, with pale text and restrained semantic colors. Frontmatter names preserve the source custom-property names where they exist; values there are normative.

### Primary

- **Steam Cyan** (`accent`): primary buttons, links, role icons, selected tabs, text selection, and visible keyboard focus.
- **Cyan Button Ink** (`accent-ink`): dark text against cyan fills and selected text.

### Secondary

- **Connection Green** (`green`): connected or active state text, health dots, the resolved connection path, and live-log status and success feedback.
- **Connection Red** (`red`): disconnected or kicked state text, unavailable health, invalid field borders, and destructive quiet actions. These are semantic states, not competing action accents.

### Neutral

- **Steam Navy** (`bg`): page background.
- **Work Navy** (`surface`): setup forms, role cards, endpoint strips, participant rows, and dialogs.
- **Raised Blue-Gray** (`raised`): language menu.
- **Structural Slate** (`line`): role-card edges, tab dividers, and dialog-footer dividers.
- **Pale Interface Ink** (`ink`): primary text.
- **Supporting Blue-Gray** (`muted`): explanations, field labels, identity, secondary controls, and metadata.
- **Floating Slate** (`floating-surface`): selected language option and toast fill.
- **Field Slate** (`field-line`): field borders and scrollbar thumb.

### Named Rules

**The Action and State Rule.** Cyan identifies interaction and focus; green and red identify connection or validation state and remain accompanied by text or a named control.

## Typography

**Display Font:** Segoe UI with system-ui and sans-serif fallbacks, as explicitly approved for this working interface.

**Body Font:** The same Segoe UI stack.

**Label/Mono Font:** Consolas with monospace fallback for the copyable Lobby ID, endpoint, active log filename, and read-only log text. Numeric inputs and participant measurement cells also use tabular figures while retaining the interface family.

**Character:** Familiar interface type keeps English, Russian, and Ukrainian labels in one coherent system. Weight and size establish hierarchy; there is no decorative display treatment.

### Hierarchy

- **Display:** the responsive page heading, with a slightly tightened letter spacing and compact line height.
- **Headline:** the role name; it steps down to 22px at the narrowest breakpoint.
- **Title:** section and dialog headings.
- **Body:** the inherited interface text. Introductory copy is bounded to 65ch; the privacy note uses 70ch.
- **Label:** field labels; primary and secondary actions use the heavier action role.
- **Supporting:** field hints use the recorded supporting role. Other compact interface copy uses 13px with inherited 1.5 line height.
- **Numeric:** prominent copyable values. The host setup port is a separate 25px, weight-600 emphasis within a taller field.
- **Log:** fixed-width records in a preserved-whitespace viewport, with a four-space tab size and horizontal scrolling for long lines. The filename uses the numeric family at the compact 13px heading-metadata size.

Participant headers and badges use 12px, table cells 13px, player names 14px at weight 600, and secondary per-player metadata 11px. These are deliberately compact diagnostics; do not apply the metadata size to forms or reading copy.

### Named Rules

**The Stable Numbers Rule.** Use tabular figures for changing measurements and numeric inputs; reserve the monospace face for explicit identifiers, addresses, and technical details.

## Layout

The main work area and footer share a centered width capped at 1180px with 32px desktop side gutters. Narrow task surfaces cap at 680px. Desktop content begins with 48px top padding; the role chooser adds 32px inside its narrow surface. The header is 82px tall and uses at least 28px horizontal padding, expanding against a 1240px alignment reference.

The spatial rhythm is observed, not a strict mathematical scale: small relationships commonly use 8px and 12px, component groups use 20–24px, and section separation uses 28–32px. Setup forms use 30px internal padding and 22px field gaps. Two-column settings use a 22px row gap and 24px column gap. The role chooser uses two equal columns with a 20px gap. Endpoint values sit in two equal columns with a 32px gap.

At 760px and below, the header becomes 74px tall, the identity is hidden, action text collapses while accessible names remain, main and footer gutters become 18px, and the endpoint strip becomes one column. Most dialog padding becomes 22px. At 460px and below, role cards become compact horizontal compositions in one column, settings become one column, and the smallest header gutters become 15px.

The participant table keeps its 900px minimum width inside a horizontally scrollable, focusable named region. Narrow displays retain real column relationships through scrolling. Long identifiers and participant names can wrap. Settings are capped by the viewport height: the content scrolls while the heading, tabs, and Apply footer remain in the modal structure.

Logs uses a wider modal (1100px), bounded to the viewport with a column height of `min(800px, calc(100dvh - 40px))`. Its heading, wrapping toolbar, notices, and footer stay outside the flexible scrolling text viewport. The viewport has 20px side margins, 18px by 20px padding, and a 120px minimum height. At 600px and below, the dialog leaves 8px side gutters, its column height becomes `calc(100dvh - 24px)`, the text viewport uses 8px margins and 14px by 12px padding, and the footer stacks its scope note above two equally flexible actions. This keeps translated controls visible at 390px without wrapping log records.

## Elevation & Depth

Depth comes primarily from tonal layers and thin borders. Resting cards, forms, endpoint strips, and the participant table have no shadows. Floating menus and toasts use a compact diffuse shadow; dialogs use a broader shadow and a dark translucent backdrop. There are no hard offset shadows or decorative lifts in the shipped interface.

### Shadow Vocabulary

- **Floating utility:** `0 12px 28px #0006`, shared by the language menu and toast.
- **Modal:** `0 24px 70px #0008`, paired with the `#080e16b8` dialog backdrop.

### Named Rules

**The Tonal Work Surface Rule.** Use surface color, spacing, and a border to organize ordinary work; reserve shadows for overlays that actually float above it.

## Shapes

The interface uses soft rectangles: 12px corners for principal work surfaces and dialogs, 8px for floating utilities, notices, and the table viewport, 6px for quiet actions, and 5px for ordinary fields and primary/secondary actions. Tabs remain square with a narrow underline. Status dots and the progress spinner are circular.

Borders are generally 1px; the active tab underline and visible focus ring are 2px. Inline SVG interface icons use unfilled paths, a 1.6 stroke, and rounded ends and joins. Ordinary icons are 22px; the role illustrations are 44px. Language flags remain named language affordances rather than decorative imagery.

## Components

### Buttons

Compact, familiar actions with a clear hierarchy.

- **Primary:** cyan fill, dark ink, 5px corners, 10px by 19px padding, and at least 43px height. Hover lightens the fill.
- **Secondary:** blue-gray fill, pale ink, and a visible border; the same dimensions as primary actions. Hover brightens the fill.
- **Quiet:** transparent fill, supporting ink, 6px corners, and 9px by 10px padding. Hover adds a tonal fill and stronger ink. Copy and Back actions use cyan text; the participant Kick action uses red.
- **States:** disabled buttons use 0.48 opacity and the default cursor. During setup requests, `aria-disabled` gives the submit button that treatment while keeping it focusable. Enabled presses scale to 0.975. Primary/secondary fill and transform transitions take 140ms with ease-out.
- **Focus:** controls share a cyan 2px visible outline. Buttons, links, inputs, and selects place it 4px outside the control. Keep it visible independently of hover.

### Cards / Containers

Flat work surfaces separate tasks through tone and space.

- **Role selection:** a bordered, 12px-corner button card with 28px padding and 274px minimum height on desktop. Hover changes the edge to cyan and slightly brightens the surface. Border/fill changes take 180ms; the card declares a 160ms transform transition.
- **Setup form:** the work-surface fill, 12px corners, 30px padding, and a vertical field rhythm.
- **Endpoint strip:** the same fill and corners, with 24px by 28px padding and an explicit Copy action beside each wrapping value.
- **Responsive behavior:** use the Layout breakpoints rather than scaling the entire component down.

### Inputs / Fields

Native inputs and selects remain recognizable inside a dark well.

- **Style:** 44px height, a dark fill, a slate 1px border, 5px corners, and 9px by 12px padding. The prominent host-port input uses 54px height.
- **Hover / Focus:** the border brightens on hover with a 160ms ease-out transition; focus uses the shared cyan outline and caret.
- **Error / Disabled:** invalid inputs get a red border through `aria-invalid`. Host and Client setup show a localized message directly beneath each invalid port or Lobby ID field and move focus to the first invalid input. If that input already has focus, a live region announces its error. The message and border clear as soon as the value is corrected. Disabled fields and selects use 0.5 opacity.

### Navigation

The shared header uses the supplied local PNG (`web/assets/logo.png`) beside the readable product name, followed by the language picker, Logs, and Settings actions on every screen. The logo fits in a 40px square on desktop and a 32px square at 760px and below. The same PNG supplies the browser favicon. Preserve the supplied asset byte-for-byte. The language picker pairs local SVG flags with language names and keeps an accessible name when the visible label collapses. The expanded trigger uses the quiet action hover fill. Opening moves focus into the options. Escape closes the picker and restores trigger focus. Logs and Settings retain accessible action names when their visible text collapses.

Browser view changes scroll to the top and focus the new heading when no dialog is open. Returning from Host or Client setup focuses the corresponding role card. A newly shown view fades in from 0.76 opacity and rises 5px into place over 160ms. The animation runs on view changes and respects reduced motion.

Settings navigation uses muted text, brighter text on hover, and cyan text with an underline for the selected tab. The tab stop moves with Left/Right, Home, and End. Each tab is associated with its panel. Settings opens on Basic and focuses that tab. Selecting a tab returns the scrollable pane to the top. Preserve the shared focus outline.

### Connection States

State badges are compact text rather than filled pills: cyan for intermediate state, green for active/connected, and red for kicked/disconnected. State labels remain readable without relying on color. Health uses a 7px dot alongside explanatory text.

### Participant Table

The table combines a darker header row, fine horizontal separators, compact per-player metadata, and tabular measurement cells. The scroll viewport has 8px corners and the shared 2px cyan focus outline, with its native zero outline offset. It is in the tab order and named by the Players heading; keyboard users can reach off-screen columns. Row objects and existing action controls are reused during polling, preserving focus.

### Connection Path

The local/Steam/peer path is the signature state visualization. Two 1px lines fill green from the left when a peer is connected, using a 350ms `cubic-bezier(0.16, 1, 0.3, 1)` transform transition. It responds to a connection-state change, not every poll. Labels wrap on narrow displays.

### Dialogs and Feedback

Native modal dialogs use the work-surface fill, 12px corners, the modal shadow, and a dark backdrop. Settings is 740px wide; confirmations are 440px wide. Both respect viewport bounds. A 160ms entrance moves from a 6px downward offset and 0.985 scale into place. Confirmation initially focuses Cancel. Settings Apply is an explicit action, with disabled, unsaved, conflict, and validation feedback states.

Logs reuses the modal treatment with a dark, 5px-corner reading well. The localized English, Russian, and Ukrainian heading shows the wrapping active filename; the toolbar pairs textual status with a secondary Pause/Resume toggle and a quiet Jump to latest action. Live status and successful copy/save feedback are green; paused, unavailable, and busy status use supporting ink. The read-only log region is named and keyboard-focusable, uses a `-3px` outline offset, and preserves horizontal and vertical scrolling. Its records are not announced as a live region. Scrolling away from the bottom stops following new records; selecting log text pauses updates, while Resume or Jump to latest restores following. Closing returns focus to the header Logs action.

The Logs footer separates a readable scope note from secondary Copy all and primary Save as actions. The bounded recent-record view can show a truncation notice; both actions operate on the entire active file, including previous runs. Busy or unavailable actions are disabled. Inline text reports empty/loading, read errors, and action results; native save cancellation does not show an error.

Runtime notices use inline explanatory text with optional technical details. Toasts are bottom-centered floating utilities and disappear after 4500ms. Progress uses a 32px spinner with a 1s linear rotation. Create and Join offer Cancel. Shutdown shows the spinner and a message about closing the tunnel. Reduced motion disables animations and transitions globally, leaving the explanatory status text available. Motion and focus CSS are preserved in the sidecar because the frontmatter component schema cannot express them.

## Do's and Don'ts

### Do:

- **Do** preserve the Steam navy, work-surface blue-gray, and cyan action relationship.
- **Do** pair semantic status color with readable state text.
- **Do** retain visible cyan keyboard focus on controls and the participant scroll region.
- **Do** keep identifiers copyable, measurements stable, and labels usable in English, Russian, and Ukrainian.
- **Do** apply the reduced-motion preference to purposeful transitions and progress animation.

### Don't:

- **Don't** promote decorative metrics above the usable address and real session state.
- **Don't** put ambient card shadows on ordinary work surfaces.
- **Don't** replace the approved familiar interface type or local inline assets with hosted fonts, icon fonts, or a new visual identity.
- **Don't** remove participant columns on narrow displays; keep the accessible scrolling table.
- **Don't** treat fixture screenshots or UI checks as proof of real Steam connectivity.
