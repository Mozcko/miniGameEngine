# `mge_ui` – immediate-mode UI (#207, ADR 0008)

Headless (core + procgen): layout, widgets and focus navigation produce a `ui::DrawList`; `mge::drawUi`
(`mge_graphics/UiDraw.h`) draws it with `Renderer2D`. Everything but the drawing is unit-tested in `tests/ui`.

| File | Contents |
|---|---|
| `Ui.h/.cpp` | `ui::Context` (begin/end, panels, rows/columns, `Size`, anchors, widgets, focus, IDs), `Style`, `NineSlice`, `UiInput` + `uiInputFrom(InputState)`, `DrawList` |
| `TouchControls.cpp` | `touchStick`, `touchButton`, `wantsTouch`: controls on the screen for the thumbs (#536) |
| `DialogueBox.h/.cpp` | `ui::DialogueBox`: draws a `DialogueRunner` – speaker (+ optional portrait), rich-text typewriter that never cuts a tag (`{p=0.3}` pauses), options as buttons, optional timed choices (`choiceTimeoutSeconds`, #timeout fallback), bounded `transcript()`; keeps the last line up while commands run (#221, #410). `typewriterReveal` is the testable core |
| `TextLayout.h/.cpp` | `wrapText`, `lineWidth`, `measureText`, `Align` |

```cpp
ui::Context ui;                                   // Built-in 8×8 font unless you pass one
void onRender() {
    ui.begin({frame.width, frame.height}, ui::uiInputFrom(m_platform->input()));
    ui.beginPanel("pause", ui::Anchor::Center, {320, 0});   // Height fits the content
    if (ui.button("Resume")) m_paused = false;
    ui.slider("Music", m_music, 0.0f, 1.0f, 0.05f);
    ui.toggle("Fullscreen", m_fullscreen);
    ui.endPanel();
    if (ui.backPressed()) m_paused = false;
    ui.end();
    m_ui2d->begin(frame.width, frame.height, 1);
    mge::drawUi(*m_ui2d, ui.drawList());
    m_ui2d->flush(*frame.cmd, frame.swapchain);
}
```

- **Layout**: children stack along the container's axis; `nextSize(width, height)` with `Size::autoSize()` (content),
  `fixed(px)`, `percent(f)` of the parent, `fill()` (what is left). Default: fill the cross axis, content on the main
  axis. Zero-size panels grow to fit. `anchored(Anchor, size, offset)` places rects in the safe area.
- **Text that doesn't fit**: wrapped labels and buttons (`TextOptions::wrap`) grow to fit their lines; everything
  else (labels, buttons, toggles, slider labels) is truncated with an ellipsis to the width it gets, and a slider keeps
  at least half its track. Each truncated or clipped text is listed in `textOverflows()` for the frame (full text +
  rect), so a game can fail a test when a string outgrows its panel (#403).
- **Input**: mouse clicks are press + release on the same widget; arrows / D-pad move focus to the nearest widget in
  that direction (sliders keep left/right), Enter / Space / gamepad South activate, Escape / East set `backPressed()`.
  `wantsMouse()` tells the game the click was on the UI.
- **IDs**: label hash + ID stack (`pushId`/`popId`, panels push their id). `"Play##main"` displays "Play".
- **More widgets**: `textField` (typed text + backspace; start the platform's text input while `wantsTextInput()`),
  `beginScroll(id, height)` / `endScroll` (clipped, mouse wheel, keeps the focused widget visible),
  `beginGrid(id, columns, cell)` / `endGrid`, `dragSource` / `dropTarget` (mouse drag, or confirm to pick up and
  confirm to drop; back cancels), `tooltip` (hover or focus, drawn on top), `beginModal` / `endModal` (dims the
  screen, takes input and focus), `richLabel` (`{#rrggbb}` colour, `{b}` bold, `{/}` / `{/b}` end, `{{`).
- **World space**: `worldToScreen(viewProj, pos, screen)`, `healthBar(center, fraction, size)`, `DamageNumbers`
  (`add`, `update(dt)`, `draw`).
- **Example**: `examples/ui_demo` – HUD, pause menu, settings (volumes, name, key rebinding), inventory.
- **Style**: colours, padding, spacing, font scale, focus outline, optional nine-slice images; `setScale` for UI
  scaling. No asset files needed.

## Controls on the screen (#536)

For games played with the fingers. They have no layout: the game says where they are, between `begin` and `end`.

```cpp
const bool phone = input.lastUsedDevice() == mge::InputDevice::Touch; // Show them only then
if (phone) {
    const glm::vec2 move = ui.touchStick("move", {{0, h * 0.4f}, {w * 0.4f, h * 0.6f}}); // -1 to 1, y down, like a gamepad's
    if (ui.touchButton("Jump", {{w - 120, h - 120}, {96, 96}})) jump();                 // .down, .released, too
}
```

- The stick appears under the thumb, wherever it lands in the area (`TouchStickOptions{radius, floating, deadzone, drawn}`), and
  follows it outside until it is lifted. Several fingers hold several controls at once.
- `wantsTouch(touch)`: this finger landed on a control or a panel, so the game ignores it (`Gestures::update` takes that).
- Panels and buttons win over a stick whose area they are in. The other widgets take the first finger as the mouse.
- `drawn = false`, or `Style`, for another look. The example is `examples/ui_demo`.
