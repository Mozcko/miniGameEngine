# `mge_ui` – immediate-mode UI (#207, ADR 0008)

Headless (core + procgen): layout, widgets and focus navigation produce a `ui::DrawList`; `mge::drawUi`
(`mge_graphics/UiDraw.h`) draws it with `Renderer2D`. Everything but the drawing is unit-tested in `tests/ui`.

| File | Contents |
|---|---|
| `Ui.h/.cpp` | `ui::Context` (begin/end, panels, rows/columns, `Size`, anchors, widgets, focus, IDs), `Style`, `NineSlice`, `UiInput` + `uiInputFrom(InputState)`, `DrawList` |
| `TouchControls.cpp` | `touchStick`, `touchButton`, `wantsTouch`: controls on the screen for the thumbs (#536) |
| `TouchGamepad.h/.cpp` | A gamepad on the screen, for the actions that a game has for a real one (#387) |
| `Glyphs.cpp` | `glyph(inputGlyph(…))`, `drawGlyph`: pictures of keys, mouse buttons and the buttons of each gamepad, without files (#548) |
| `Subtitles.h/.cpp` | `Subtitles`: who says what, from a dialogue, a voice line or an `.srt`/`.vtt` file (#535) |
| `DialogueBox.h/.cpp` | `ui::DialogueBox`: draws a `DialogueRunner` – speaker (+ optional portrait), rich-text typewriter that never cuts a tag (`{p=0.3}` pauses), options as buttons, a limit of time for one choice from the script (`-> Say nothing. #timeout:6`, `choiceTimeScale`), optional timed choices (`choiceTimeoutSeconds`, #timeout fallback), bounded `transcript()`; keeps the last line up while commands run (#221, #410). `typewriterReveal` is the testable core |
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
- **`TouchGamepad`** (`<mge/ui/TouchGamepad.h>`, #387) is a stick, buttons and an area to look around, which write to a gamepad of
  `InputState`: what is bound to a gamepad works on a phone without another line. It comes with the first finger (on phones, it is
  there from the start) and goes with a key or a real gamepad. Call `platform->setTouchMovesMouse(false)`, so that a finger
  doesn't click too:

  ```cpp
  m_touchUi.begin(screen, uiInputFrom(platform->input()), notch); // At the start of the update
  m_pad.update(m_touchUi, platform->input(), options);            // options.buttons: button, label, place, size
  controller.look(m_pad.look().x * 0.35f, -m_pad.look().y * 0.35f);
  m_touchUi.end();                                                // Drawn at the end of the frame
  ```
- `drawn = false`, or `Style`, for another look. The example is `examples/ui_demo`.

## Subtitles, large text and high contrast (#535)

```cpp
mge::ui::Subtitles subtitles;
audio->playVoiceStream("vo/" + line.id + ".ogg");
subtitles.say(line, {audio->voiceStreamSeconds()}); // A DialogueLine; or say("Ash", "The bridge is out.")
subtitles.caption("Door creaks");                   // [Door creaks], for a sound that matters
subtitles.update(dt);
subtitles.draw(ui); // Between begin and end, at the bottom of the screen
```

- Without the seconds of a voice, a line stays as long as it takes to read (`settings.charactersPerSecond`). Long ones are cut into
  parts of two lines, at the end of a sentence if they can, and the parts share the time.
- Another line of the same speaker ends the one before; those of others are shown together. `clear()` when the player skips.
- `whileTrue` instead of the seconds: the last part stays as long as the voice does.
- For a video or a cutscene, `SubtitleTrack::load("intro.srt")` (or `.vtt`) and, each frame, `subtitles.follow(&track, video.time())`.
- `settings` are for the player: `enabled`, `captions`, `speakerNames`, `speakerColors`, `textScale`, `background`.

`ui.setTextScale(1.5f)` makes the texts larger, and the widgets around them, but not the paddings as `setScale` does. The built-in
font keeps whole pixels; with a TTF any size is sharp. `ui.style() = Style::highContrast()` is white, black and yellow with
outlines, with a contrast of 7 or more. Leave room in the layout for both: columns that grow, no text over pictures. The colours
of the whole game: [`GpuModule::setColorVision`](../gpu/README.md#colour-blindness-535). Example: `examples/ui_demo`, Settings →
Accessibility.

## Fonts, outlines and shadows (#533)

```cpp
mge::GpuFont font = mge::GpuFont::create(device, mge::loadFontAtlas("fonts/inter.json")); // Made by `mge font`
ui.setFont(&font.font, 22.0f);                    // All texts, 22 pixels tall
ui.style().textEffects.shadow = {1.0f, 2.0f};     // Also outline, glow; × scale
mge::drawUi(renderer2d, ui.drawList(), {{&font.font, &font}});
```

Dialogue boxes and subtitles use them, too. Such a font is sharp with any `setScale` and `setTextScale`; `ui.setFont(nullptr, 16.0f)`
is the built-in one again. Example: `examples/dialogue` with `DIALOGUE_FONT=fonts/inter.json`.
