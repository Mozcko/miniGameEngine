# Guide: a 3D action game (examples/action3d)

This walkthrough explains how `examples/action3d` is put together: a third-person action slice with stamina
combat, dodge rolls, skeletons with navmesh AI, lock-on, a bonfire checkpoint, and the corpse run. Everything is
built in code, with no asset files. The same structure works with real models: replace `buildHumanoid()` with
`loadGltfFile("hero.glb")`.

Run it:

```bash
cmake --build --preset dev --target action3d && ./build/action3d
```

Controls:

| Action | Keyboard / mouse | Gamepad |
|---|---|---|
| Move | WASD | Left stick |
| Look | Mouse | Right stick |
| Roll | Space | East (B / Circle) |
| Light attack | LMB / J | RB |
| Heavy attack | RMB / K | LB |
| Rest at the bonfire | E | South (A / Cross) |
| Lock on | Q / MMB | R3 |
| Pause | Esc | Start |

`ACTION3D_DEMO=1` plays by itself. `mge capture --frames 90` (engine-wide `MGE_CAPTURE`, #357) saves
frame 90 as PNG + JSON and quits.

## 1. Split the rules from the view

| File | Role |
|---|---|
| `Action3D.h/.cpp` | `action3d::Game`: all rules. Headless and deterministic, stepped at 60 Hz. Tested in `tests/examples/test_action3d.cpp`. |
| `Humanoid.h/.cpp` | `buildHumanoid(style)`: a skinned `GltfModel` built in code, with its animation clips. |
| `Action3DApp.cpp` | The view: input, camera, rendering, sounds, HUD, and menus. |

The game never touches the GPU, and the view never changes game state directly. Each fixed step works like this:

1. The app builds an `action3d::Input`: a camera-relative move vector, plus flags for light, heavy, roll, and interact.
2. It calls `game.step(input)`.
3. It drains `game.events()`, a list of things that happened (`EnemyHit`, `PlayerDied`, `Rested`…). The view turns these into sparks, screen shake, and sounds.

Because of this split, the combat tests run in milliseconds and need no window. For example, "a roll's i-frames dodge a strike" and "dying twice loses the souls" are both tested headlessly.

```cpp
void onFixedUpdate(float) override {          // config.tickRate = 60 = 1 / Game::kStep
    action3d::Input input = m_pending;        // Edge-triggered buttons latched in onUpdate
    const glm::vec2 stick(m_platform->axis("MoveX"), m_platform->axis("MoveZ"));
    const glm::vec3 move = m_camera.right() * stick.x - m_camera.flatForward() * stick.y;
    input.move = glm::vec2(move.x, move.z);
    m_pending = {};
    m_game.step(input);
    for (const action3d::Event& e : m_game.events()) onEvent(e);
    m_game.events().clear();
}
```

Button presses are latched in `onUpdate` (`m_pending.light |= wasActionPressed("Light")`). Without the latch, a
press that happens on a frame with no fixed step would be lost.

## 2. The level: one mesh for drawing, collision, and AI

`Arena::dungeon()` lays out the room as boxes: floor, walls, and pillars. It merges them into one `MeshData` and
uses that mesh three ways:

- **Drawing:** `device.uploadMesh(arena.mesh)`.
- **Collision:** a `MeshCollider`. The player's capsule slides along it, and the camera's spring arm raycasts against it.
- **AI:** a `NavMesh` built from the same triangles. Only the walkable ones count, so the pillars become holes the skeletons path around.

## 3. Characters: skinned glTF built in code

`buildHumanoid()` fills a `GltfModel` exactly as the glTF loader would:

- **Nodes:** an armature root, then one node per bone (hips → spine → head and arms; hips → legs; right arm → sword), then the mesh node.
- **Skin:** the bones in joint order, plus one inverse bind matrix each (the inverse of the bone's bind-pose translation).
- **Mesh:** one box per body part. Every vertex has `JOINTS_0 = (bone, 0, 0, 0)` and `WEIGHTS_0 = (1, 0, 0, 0)`, so each box follows exactly one bone.
- **Animations:** rotation and translation keys per bone. The key times are the rules' timings: the light attack's slash spans 0.15–0.3 s, which is exactly `Rules::lightHitStart` to `lightHitEnd`.

The upload and instancing flow is the same as for any glTF:

```cpp
m_model = mge::uploadModel(device, action3d::buildHumanoid({}));
Character c;
c.instance = mge::instantiateModel(m_registry, m_model);         // One entity per node
c.body = /* the entity with SkinnedModelComponent */;
m_registry.add<mge::AnimationPlayer>(c.body, {action3d::kIdle, 0.0f, 0.0f, true});
```

**Driving clips from the rules.** The app doesn't run its own animation state machine. The rules already know what
the character is doing (`action()`) and for how long (`actionTime()`). Each frame the view does this:

1. Pick the clip for the current action.
2. Set `AnimationPlayer::time` to the action time, with `speed = 0`.
3. Call `updateSkinnedModels(registry, 0)` (with many characters, `updateSkinnedModels(registry, 0, &app.jobs())` poses them on
   several threads) and then `TransformSystem::update(registry)`.

Because the clip time is the rules' time, the sword is always mid-swing exactly when the hit window is open. The
skeletons reuse the heavy clip: the windup, strike, and recover states each map to one segment of it.

Move the character by writing its armature root's `Transform`: the position comes from `playerPosition()`, and the
rotation is `angleAxis(yaw, up)`.

## 4. Third-person camera and lock-on

`mge::ThirdPersonCamera` (core) does four things:

- It orbits the pivot (the player's feet plus `pivotOffset`) with mouse or right-stick input.
- It smooths following and zoom.
- It pulls in when the boom hits a wall, through a probe you provide:

```cpp
m_camera.setCollisionProbe([this](const glm::vec3& o, const glm::vec3& d, float maxDist) -> std::optional<float> {
    if (auto hit = m_game.arena().collider.raycast(mge::Ray(o, d), maxDist)) return hit->distance;
    return std::nullopt;
});
```

- In open-topped levels (rooms without ceilings), set `obstructionLift` (degrees, e.g. 40): when the boom is
  blocked, the camera first looks down more steeply to see over the wall, and only pulls in for what that can't
  clear. The player's chosen pitch is kept, and the camera settles back once the way is clear.

For lock-on, Q first asks the rules for `lockOnCandidate()`, the closest living enemy in front of the player. If
there is none, it falls back to `mge::selectLockOnTarget` from the camera's view. While locked, call
`camera.setLockOnTarget(enemy + chest height)` every frame. Clear the lock when the enemy dies, the player dies, or
the enemy gets too far away. Movement stays camera-relative: `flatForward()` and `right()` turn the stick into a
world direction.

## 5. Lighting: moon, shadows, bonfire

Set up the scene lighting in this order:

1. **Lighting:** a dim blue sun stands in for moonlight, with hemisphere ambient and dark fog.
2. **Shadows:** `ShadowMap` and `computeShadowCascades`. The callback draws the casters: the arena, the bonfire, and `drawSkinnedModels(registry, pass, palette)`. It runs before the main pass, after `prepareSkinnedModels` has filled the joint palette, so the characters cast animated shadows.
3. **Local lights:** a warm `LocalLight::point` at the bonfire, its intensity flickering with two sines. It brightens when you rest. A blue point light marks the soul drop.

## 6. Particles and feel

`ParticleEmitter` handles the effects, using `particles::fire()` for the bonfire, a slower fire for the soul
wisps, and `particles::sparks()` bursts on hits. `ParticleRenderer` draws them as billboards after the opaque
geometry: call `add(emitter, eye, cameraRight, cameraUp)` for each emitter, then `flush(renderer)`.

Hits also set a short camera shake, which offsets the camera transform by a decaying amount. Sounds are sfxr presets
from `mge_synth` (`sfx::hurt`, `sfx::coin`, `sfx::powerUp`…), registered once with `audio->addSfx`.

## 7. HUD and menus with mge::ui

The HUD is one `ui::Context`, built every frame and drawn with `drawUi(renderer2D, ui.drawList())`:

- **Player bars:** two `progressBar`s in a panel for health and stamina, and a `label` with the soul count.
- **Enemy bars:** `ui::worldToScreen(viewProj, enemy + head height, screen)` projects each enemy's head to the screen, then `healthBar(point, fraction, size)` draws the bar. Bars are hidden at full health.
- **Lock-on marker:** a small white `healthBar` drawn at the locked enemy's chest.
- **Rest prompt:** a `label` shown while `nearBonfire()` is true.
- **Death screen:** a band and "YOU DIED" drawn with `Renderer2D`. After 3 s, `game.respawn()` runs.

While the game runs, the context gets an empty `UiInput`, so clicks go to the sword and not the HUD. In the pause and
settings screens it gets `uiInputFrom(platform->input())`. The settings screen has these widgets:

- `slider` for look sensitivity and volume (`audio->setMasterVolume`)
- `toggle` for invert Y and shadows

## 8. Saving at the bonfire

`game.setSaveFile(userDataPath("miniGameEngine", "action3d") / "save.json")` sets the save location. Resting
writes `SaveState` (souls, the soul drop, and whether you have rested) through `writeSaveFile`, which adds a version
and a CRC. At startup, `loadFromFile()` continues from the last bonfire.

## Where to go next

- **Real assets:** load a rigged `.glb`, look up clips with `skin.findClip("Run")`, and keep the same "clip time = rules time" mapping.
- **Smoother blending:** add an `Animator` with crossfades instead of `AnimationPlayer`.
- **More content:** give `Arena` more rooms and a boss. The rules and tests extend without touching the view.
