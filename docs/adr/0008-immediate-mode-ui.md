# 0008. Immediate-mode UI with per-ID state, headless, drawn through a draw list

- Status: Proposed
- Date: 2026-12-10
- Issues: #207

## Context

`Renderer2D`/`Batch2D` draw rects, images and text, but games need widgets: pause menus, settings screens, inventories,
HUDs, dialogue boxes. They must work with mouse, keyboard **and gamepad focus navigation**, scale with DPI, and be
testable headless like the rest of the engine (ADR 0003). #207 asks to choose immediate or retained mode.

## Decision

1. **Immediate mode.** Widgets are function calls made every frame (`if (ui.button("Resume")) …`, `ui.slider("Music",
   volume, 0, 1)`); the game's own variables are the state. The context keeps only what has to survive between frames,
   by widget ID: focus, the widget the mouse pressed, panel sizes (later: scroll offsets, text-edit cursors).
   IDs hash the label and an ID stack (`pushId`, panels); `"Play##menu"` shows "Play" with a distinct ID.
2. **Layout in the same pass**: containers (panels, rows, columns) stack children along an axis with padding and
   spacing; sizes are `Auto` (content), `Fixed`, `Percent` of the parent, or `Fill` (the rest). Panels with a zero
   size grow to fit and are positioned with the size they measured the previous frame (one frame of latency the
   first time a panel appears). Anchors place panels inside the safe area. `setScale` scales the whole style.
3. **Navigation on last frame's widgets**: every focusable widget registers its rect; arrow keys / D-pad move focus
   to the nearest widget in that direction (distance along it + twice the sideways offset), confirm activates the
   focused one, back is reported to the game. Widgets that use left/right themselves (sliders) keep them.
4. **Headless library + draw list.** `mge_ui` depends only on `mge_core` and `mge_procgen` (fonts, text measuring)
   and outputs a `DrawList` (rects, outlines, text, images, clips). `drawUi` in `mge_graphics` turns it into
   `Renderer2D` calls. Textures are opaque pointers in the list.

## Alternatives considered

- **Retained mode** (a widget tree with objects, events and bindings): natural for editors and data-bound screens,
  but needs object lifetimes, callbacks and synchronisation between game state and widgets – more API for C/Python to
  bind, and harder to test frame by frame.
- **Dear ImGui / RmlUi / Nuklear**: mature, but Dear ImGui targets tools (its look and gamepad navigation are not
  game-menu oriented), RmlUi is a large retained HTML/CSS engine, and all bring their own renderer integration and
  fonts. A small engine-native layer fits the procedural-first, dependency-light approach.
- **Layout solver passes (flexbox-like, two passes per frame)**: exact sizes on the first frame, but every widget
  would be called twice or recorded and replayed; the one-frame latency for new auto-sized panels is invisible in
  practice.

## Consequences

- Menus are plain code next to the game logic; there is no UI state to keep in sync.
- Everything except the final drawing is unit-testable (layout rects, focus order, hit testing, wrapping).
- Widgets that need memory (text fields, scroll lists, drag & drop) store it by ID in the context; complex screens
  that would benefit from retained structure can still be built on top.
- Follow-ups in #207: text field (gamepad + text input), scroll list, inventory grid with drag & drop, tooltips,
  modal dialogs, rich text spans, world-space health bars and damage numbers, the example with a pause menu,
  settings (volume, key rebinding) and an inventory.
