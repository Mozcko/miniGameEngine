# action2d

The 2D action-platformer vertical slice (#226): a template for metroidvanias, precision platformers and action
roguelites, built from the engine's 2D pieces. Zero assets by default.

**Goal**: find the dash in the Shrine, come back to the Hall where the dash opens the gate, cross the Cave and
defeat the guardian in the Arena. Rest at a save point to save; *Continue* on the title screen loads it.

| | Keyboard | Gamepad |
|---|---|---|
| Move | A / D or arrows | Left stick |
| Jump | Space | A (South) |
| Attack | J | X (West) |
| Dash (after the pickup) | K or Left Shift | RB |
| Rest and save (at a save point) | W / Up | Y (North) |
| Map | M | Back |
| Pause | Esc | Start |

- **Logic** (`Action2D.h/.cpp`, headless and tested in `tests/examples/test_action2d.cpp`): five code-built rooms
  (ASCII), edge exits between rooms, `KinematicController2D` player (coyote time, jump buffer, dash), attack with
  knockback and invulnerability, walkers, flyers and a jumping mini-boss, ability gating (the gate is solid until the
  dash), save files through `writeSaveFile`.
- **View** (`Action2DApp.cpp`): procedural pixel sprites in a `SpriteSheet` with `SpriteAnimator` animations
  (idle/run/jump/fall/attack/hurt), hit sparks and dust (`ParticleEmitter` + `drawParticles2D`), `Camera2D` shake,
  `HitStop`, fades between rooms, HUD, boss health bar, map and pause screens (`mge_ui`), synthesized sound effects.
- **Optional sprite pack**: put `assets/action2d/player.png` and `player.json` (an Aseprite JSON export with tags
  `idle`, `run`, `jump`, `fall`, `attack`, `hurt`) in the asset folder (or an asset pack) to replace the player.
- Saves go to the user data folder (`MGE_USER_DATA_DIR` overrides it). `ACTION2D_START=play|map|pause` skips the title
  screen (smoke tests); `ACTION2D_ROOM=n` starts in room n; `mge capture --frames 90` (or `MGE_CAPTURE=90:dir MGE_CAPTURE_EXIT=1`) saves frame 90 and quits.
