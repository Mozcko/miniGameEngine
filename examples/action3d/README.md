# action3d – 3D action vertical slice (#225)

A dungeon room, stamina combat, a dodge roll with i-frames, two skeletons with navmesh AI, lock-on, a bonfire
checkpoint with saves and the corpse run. Procedural content: no asset files. Walkthrough: `docs/GUIDE_3D_ACTION.md`.

| File | What |
|---|---|
| `Action3D.h/.cpp` | The rules (`action3d::Game`), headless and deterministic at 60 Hz; tested in `tests/examples/test_action3d.cpp`. |
| `Humanoid.h/.cpp` | `buildHumanoid(style)`: a skinned glTF model built in code (box per bone) with idle / run / roll / light / heavy / hit / death clips timed to the rules. |
| `Action3DApp.cpp` | The view: third-person camera with lock-on, shadows, bonfire light, particles, sounds, HUD, death screen, pause / settings. |

Controls: WASD / left stick move, mouse / right stick look, Space / East roll, LMB·J / RB light, RMB·K / LB heavy,
E / South rest, Q·MMB / R3 lock-on, Esc / Start pause. `ACTION3D_DEMO=1` plays itself; `mge capture --frames n`
(`MGE_CAPTURE=n:dir MGE_CAPTURE_EXIT=1`) saves a frame and quits.
