# breakout – zero-asset Breakout (#234)

A complete small game with no files: coloured rects and the built-in 8×8 font through `Renderer2D`, sounds from the
`mge::sfx` presets.

| File | What |
|---|---|
| `BreakoutLogic.h/.cpp` | The rules, headless and deterministic: paddle, ball, 10×6 brick wall (the top row takes two hits), 3 lives, score, pause/restart, and an `autopilot()`. Tested in `tests/examples/test_breakout.cpp`. |
| `BreakoutApp.cpp` | The application: input → `breakout::Input`, `step()` on the fixed tick, drawing, sounds. |

Controls: **A/D** or arrows move, **Space** launches, **P** pauses, **R** restarts, **F1** performance overlay, **Esc** quits.
Gamepad: left stick moves, South (A/Cross) launches, Start pauses, Back restarts.
`BREAKOUT_DEMO=1` lets the autopilot play.

Collision: the ball moves in sub-steps no longer than half its radius, so it cannot skip over a brick or the paddle even
at high speed. The paddle bounce angle depends only on where the ball lands (up to ±60° at the edges); every broken brick
speeds the ball up a little.

Run: `cmake --build --preset dev --target run-breakout`. Smoke test: 120 frames offscreen.
