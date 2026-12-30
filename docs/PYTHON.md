# Python Bindings (`import mge`) Reference & Guide

The `mge` Python package provides idiomatic, high-performance Python 3.10+ bindings for `miniGameEngine`. Built with [nanobind](https://github.com/wjakob/nanobind) and packaged via [scikit-build-core](https://scikit-build-core.readthedocs.io/), it enables scripting games, rapid prototyping, headless simulations, and unit testing while preserving the raw performance of the underlying C++17 engine.

---

## 1. Installation & Build

### Requirements
- **Python**: 3.10, 3.11, 3.12, 3.13, or 3.14
- **C++ Compiler**: GCC 10+ or Clang 12+ supporting C++17
- **CMake**: 3.20+ and Ninja build tool
- **System Libraries**: Standard dependencies for Linux (see `scripts/ci-install-deps.sh`), including SDL3 development libraries (or built from source by CMake).

### Prebuilt wheels (PyPI)
Once the next tagged release is published, install the prebuilt wheel. It needs no compiler, CMake or SDL3, because SDL3 is linked into the extension. The distribution is called **`minigameengine`** (the name `mge` is taken on PyPI); the import name is still `mge`:
```bash
pip install minigameengine
python -c "import mge"
```
Wheels are built by `.github/workflows/wheels.yml` with cibuildwheel:
- manylinux_2_28, for x86_64 and aarch64;
- CPython 3.10 and 3.11, plus one **abi3** wheel that covers CPython 3.12 and newer.

Every wheel is tested with pytest inside the build container. Pushing a `vX.Y.Z` tag publishes the sdist and the wheels through PyPI trusted publishing, so there is no token in the repository secrets.

One-time setup on pypi.org before the first release: add a trusted publisher for project `minigameengine` with owner `Mozcko`, repository `miniGameEngine`, workflow `wheels.yml` and environment `pypi`. Also create the `pypi` environment in the repository settings.

### Local Source Installation
Install directly in your active virtual environment or user site:
```bash
# Standard editable or in-place installation:
pip install -v -e .

# Or install release wheel:
pip install -v .

# With optional test tools (pytest, numpy):
pip install -v ".[test]"
```

### Git Tag Installation
Install directly from GitHub repository tags:
```bash
pip install "git+https://github.com/Mozcko/miniGameEngine@v2.1.1"
```

### Building via CMake Directly
When hacking on the C++ bindings directly:
```bash
cmake -B build -G Ninja -DMGE_BUILD_PYTHON=ON
cmake --build build --target _mge
export PYTHONPATH="$(pwd)/bindings/python:$(pwd)/build/bindings/python"
```

---

## 2. Architecture & Design Principles

### Direct C++ nanobind Layer
Following **ADR 0006**, the Python bindings wrap the engine's internal C++17 API directly using `nanobind` rather than calling through the C ABI (`mge_c`). This provides:
- Negligible call overhead and minimal binary size.
- Direct standard library and buffer protocol integration (`Py_buffer`).
- Idiomatic object-oriented classes with operator overloading.
- Full type stubs (`.pyi`) generated via `nanobind.stubgen`.

### GIL & Concurrency Rules
1. **GIL Release in `Application.run()`**: When `app.run()` starts the engine loop, it releases the Python Global Interpreter Lock (`nb::call_guard<nb::gil_scoped_release>()`).
2. **Synchronous Callbacks**: Every hook into Python (`on_init`, `on_update`, `on_fixed_update`, `on_render`, `on_shutdown`, and ECS systems) re-acquires the GIL (`nb::gil_scoped_acquire`).
3. **Main-Thread Exclusivity**: Like the C++ engine, all engine lifecycle and rendering operations execute strictly on the main thread.
4. **Worker Thread Concurrency**: Python background threads (`threading.Thread`) run concurrently during engine execution without deadlocking. Python callbacks are never invoked from internal engine `JobSystem` worker threads.

### GPU Handle Lifetime & Shutdown Safety
Every GPU mesh and texture created through Python is registered with the engine's `GpuResourceTracker`.
- On application shutdown or device destruction, all still-alive GPU handles are safely invalidated before destroying the device.
- In Debug builds, any unreleased handles generate a warning: `1 GpuMesh released at shutdown – release them in onShutdown`.
- Calling `renderer.draw_mesh()` or `renderer.draw_image()` on an invalidated handle raises `mge.EngineError`.
- `mesh.destroy()` and `texture.destroy()` are safe, idempotent no-ops post-shutdown.

---

## 3. Quickstart Example

Here is a simple interactive game with a 3D spinning cube, procedural audio, and 2D UI:

```python
import math
import mge

class SpinningCubeGame(mge.Application):
    def __init__(self):
        super().__init__(title="Spinning Cube", width=1280, height=720, vsync=True)
        self.cube = None
        self.coin_sfx = None
        self.rot_y = 0.0

    def on_init(self):
        self.input.bind_action("jump", "Space")
        self.input.bind_action("quit", "Escape")

        # Procedural cube mesh and audio sound effect
        self.cube = self.renderer.create_cube(size=1.5)
        self.coin_sfx = self.audio.create_sfx(mge.SfxPreset.COIN)

        # Camera setup
        view = mge.Mat4.look_at(mge.Vec3(0, 2, 4), mge.Vec3(0, 0, 0), mge.Vec3(0, 1, 0))
        proj = mge.Mat4.perspective(math.radians(60.0), 16.0 / 9.0, 0.1, 100.0)
        self.renderer.set_camera(view, proj)

        return True

    def on_update(self, dt):
        if self.input.is_action_pressed("quit"):
            self.request_stop()

        if self.input.is_action_pressed("jump"):
            self.audio.play(self.coin_sfx)

        self.rot_y += dt * 1.5

    def on_render(self):
        # 3D Render
        model = mge.Mat4.rotate(self.rot_y, mge.Vec3(0, 1, 0))
        self.renderer.draw_mesh(self.cube, model)

        # 2D Immediate UI
        self.renderer.draw_rect(20, 20, 320, 50, mge.Vec4(0, 0, 0, 0.7))
        self.renderer.draw_text(f"FPS: {self.time.fps:.0f} | Space: Sound", 35, 35, 1.0, mge.Vec4(1, 1, 1, 1))

    def on_shutdown(self):
        # Explicit cleanup removes GPU shutdown warnings
        if self.cube:
            self.cube.destroy()

if __name__ == "__main__":
    app = SpinningCubeGame()
    raise SystemExit(app.run())
```

---

## 4. API Reference

### Lifecycle & Application (`mge.Application`)
Subclass `mge.Application` to define your game:
- `__init__(title="miniGameEngine", width=1280, height=720, headless=False, modules=15, tick_rate=60, max_frames=0, vsync=True)`
- Lifecycle Hooks:
  - `on_init() -> bool`: Executed after subsystem initialization. Return `False` to abort startup.
  - `on_fixed_update(fixed_dt: float)`: Runs at fixed intervals (by default 60 Hz) for deterministic physics and logic.
  - `on_update(dt: float)`: Runs once per frame with variable scaled delta time.
  - `on_render()`: Runs once per frame to issue draw commands.
  - `on_shutdown()`: Runs before destroying engine modules and GPU devices.
- Control Methods:
  - `run() -> int`: Starts game loop; releases GIL.
  - `request_stop()`: Signals the loop to exit after the current frame.
  - `set_manual_clock(auto_step=1.0/60.0)`: Replaces steady clock with deterministic manual clock for tests and headless simulations.
- Properties:
  - `time`: `mge.Time` (`delta`, `fixed_delta`, `alpha`, `elapsed`, `frame_count`, `fps`, `time_scale`).
  - `input`: `mge.Input` (`bind_action`, `bind_axis`, `is_action_down`, `is_action_pressed`, `inject_key`, etc.). Keys are
    `mge.Key` / `mge.MouseButton` values or names in any case: `"A"`, `"7"`, `"F5"`, `"Left"` (the arrow), `"LeftShift"`,
    `"MouseLeft"`. An unknown name raises `ValueError`. `inject_key` works headless, and `pressed`/`released` last one frame.
    Gamepads (#206): `gamepad_count`, `gamepad_connected(pad)`, `gamepad_down/pressed/released(pad, "South")`,
    `gamepad_axis(pad, "LeftX")` and `gamepad_stick(pad, left)` (deadzones applied), `rumble(pad, low, high, ms)`,
    `last_device` (`"keyboard_mouse"`/`"gamepad"`), `bind_action_gamepad(action, pad, button)`,
    `bind_axis_gamepad(axis, pad, gamepad_axis, scale=1.0)`, and `inject_gamepad*` for headless tests.
    Unknown names raise `ValueError`, slots outside 0..3 raise `IndexError`.
  - `world`: `mge.World` (ECS coordinator).
  - `renderer`: `mge.Renderer` (Mesh, Texture, UI drawing).
  - `audio`: `mge.Audio` (Sound effect and music playback).
  - `viewport`: `tuple[int, int]` (Framebuffer dimensions).

### Linear Algebra & Math
Value types with operator overloading, arithmetic, and NumPy zero-copy buffer protocol:
- **`mge.Vec2(x, y)`**: `.x`, `.y`, `+`, `-`, `*`, `/`, `dot()`, `length()`, `norm()`, `normalized()`.
- **`mge.Vec3(x, y, z)`**: `.x`, `.y`, `.z`, `+`, `-`, `*`, `/`, `cross()`, `dot()`, `length()`, `norm()`, `normalized()`.
- **`mge.Vec4(x, y, z, w)`**: `.x`, `.y`, `.z`, `.w`, `+`, `-`, `*`, `/`, `dot()`, `length()`, `norm()`, `normalized()`.
- **`mge.Quat(x=0, y=0, z=0, w=1)`**: Quaternions representing 3D rotations.
  - `Quat.identity()`, `Quat.angle_axis(angle_rad, axis_vec3)`, `Quat.from_euler(pitch, yaw, roll)`.
  - `.x`, `.y`, `.z`, `.w`, `*` (composition or vec3 transformation), `inverse()`, `conjugate()`, `to_euler()`, `normalized()`.
- **`mge.Mat4`**: 4x4 Transformation matrices.
  - `Mat4.identity()`, `Mat4.translation(vec3)`, `Mat4.scaling(vec3)`, `Mat4.rotation(rad, axis)`.
  - `Mat4.perspective(fov_rad, aspect, near, far)`, `Mat4.look_at(eye, center, up)`.
  - `m1 * m2` or `m1 @ m2`, `m * v4`, indexing via `m[row, col]` or linear offset `m[0..15]`.
- **NumPy Zero-Copy Interoperability**:
  ```python
  import numpy as np
  v = mge.Vec3(1.0, 2.0, 3.0)
  arr = np.asarray(v)  # Shape (3,), dtype float32, shares memory
  arr[0] = 42.0
  assert v.x == 42.0
  ```

### ECS (Entity Component System)
Lightweight sparse-set ECS supporting built-in and pure Python components:
- **`mge.Entity`**: 64-bit handle. `world.create()` and `world.destroy(entity)`.
- **Built-in Components**:
  - `mge.Transform(position, rotation, scale)`
  - `mge.Camera(fov_y, near_plane, far_plane, is_orthographic, ortho_size)` (also `.fov` in degrees)
  - `mge.CharacterController(mode, speed, jump_speed, gravity, is_grounded)`
  - `mge.RigidBody(velocity, mass, restitution, gravity_scale)`; those that rotate, in *Rigid bodies*
- **Python Custom Components**:
  Any Python class can be used as an ECS component:
  ```python
  class Velocity:
      def __init__(self, vx, vy, vz):
          self.v = mge.Vec3(vx, vy, vz)

  e = world.create()
  world.add(e, Velocity(1, 0, 0))
  assert world.has(e, Velocity)
  vel = world.get(e, Velocity)
  ```
- **Automatic Weakref Safety**: When an entity is destroyed or a component removed, all Python component instances are unreferenced immediately.
- **Pointer & Iteration Safety**: In the underlying runtime ECS storage, pointers stay valid across adds; removing a component or destroying an entity invalidates pointers to that component and to the one that was last in its pool. Inside `world.each()`, you may safely create entities, add/remove components, or destroy entities: newly created entities are not visited in that pass, and destroyed entities or removed components are safely skipped.
- **Multi-Component Queries (`world.each`)**:
  ```python
  # Iterator / Generator syntax:
  for ent, tr, vel in world.each(mge.Transform, Velocity):
      tr.position += vel.v * dt

  # Callback syntax:
  world.each(lambda ent, tr, vel: print(ent, tr.position), mge.Transform, Velocity)
  ```
- **Systems (`world.add_system`)**:
  ```python
  def move_system(dt):
      for ent, tr, vel in world.each(mge.Transform, Velocity):
          tr.position.x += vel.v.x * dt

  world.add_system(mge.SystemPhase.UPDATE, "MovementSystem", move_system)
  ```

### Graphics & Immediate 2D UI
- **`mge.Mesh`**:
  - `Mesh.create_cube(size=1.0)`
  - `Mesh.create_sphere(radius=0.5, rings=16, sectors=16)`
  - `Mesh.create_plane(width=1.0, depth=1.0)`
  - `Mesh.create_cylinder(radius=0.5, height=1.0, sectors=16)`
  - `Mesh.upload(vertices_list, indices_list)`: flat lists of x, y, z and of 3 indices per triangle; white, with smooth normals
  - `Mesh.create_dynamic()`: changes every frame, see ropes and cloths
  - `.destroy()`, `.is_alive`
- **`mge.Texture2D`**:
  - `Texture2D.create_rgba(width, height, bytes)`
  - `Texture2D.create_solid(width, height, color_vec4)`
  - `Texture2D.load(path)`, `Texture2D.load_async(path)` (see [Rendering Setup & Assets](#rendering-setup--assets))
  - `.destroy()`, `.is_alive`, `.state`, `.width`, `.height`
- **`mge.Renderer`**:
  - `renderer.set_camera(view_mat4, proj_mat4)`
  - `renderer.set_lighting(lighting)`
  - `renderer.set_time_of_day(hour)`
  - `renderer.draw_mesh(mesh, transform, tint=Vec4(1,1,1,1), texture=None)` (a `Mat4` or a `Transform`; the texture
    replaces the tint). Draws are recorded and drawn when `on_render` ends, after the shadow pass.
  - `renderer.draw_rect(x, y, w, h, color)`
  - `renderer.draw_rect_outline(x, y, w, h, color, thickness=1.0)`
  - `renderer.draw_line(x0, y0, x1, y1, color, thickness=1.0)`
  - `renderer.draw_text(text, x, y, scale=1.0, color=Vec4(1,1,1,1))`
  - `renderer.draw_image(texture, x, y, w, h, color=Vec4(1,1,1,1))`

### Rendering Setup & Assets
Lights are components: `PointLight` (at its entity's `Transform`) and `SpotLight` (along its -Z). Scenes save them.
Hundreds of lights are fine; keep their ranges short.

```python
def on_init(self):
    r = self.renderer
    r.set_shadows(mge.ShadowSettings(resolution=2048, max_distance=40))  # None turns them off
    r.set_gpu_driven(True)  # For thousands of draws per frame: the GPU culls them (#521)
    r.set_post(mge.PostSettings.modern())  # or PostSettings(bloom=True, tonemap=mge.Tonemap.ACES, ...)
    # antialiasing=mge.Antialiasing.TAA and motion_blur=0.5 look like film; r.reset_history() at a camera cut (#523)

    r.time_of_day = 8.0
    r.day_length = 600.0  # Seconds per 24 hours; 0 stops the clock
    r.auto_lighting = True  # Sun, ambient and fog follow the time of day; r.get_lighting() reads them

    lamp = self.world.create()
    self.world.add(lamp, mge.Transform(position=mge.Vec3(0, 2, 0)))
    self.world.add(lamp, mge.PointLight(color=mge.Vec3(1, 0.7, 0.4), intensity=3, range=8, cast_shadow=True))

    mge.mount_asset_pack("assets.pak")  # Written by `mge pack`; loaders read it before loose files
    self.crate = mge.Texture2D.load_async("textures/crate.png")  # Decoded on a worker thread

def on_render(self):
    loading = self.assets_progress  # requested, completed, failed, fraction
    if loading.fraction < 1:
        self.renderer.draw_text(f"Loading {loading.fraction:.0%}", 20, 20)
```

`Texture2D.load(path)` blocks and raises `EngineError` when the file can't be read. A `load_async` texture draws
nothing until its `state` is `AssetState.READY`; a failed one stays `FAILED`. `app.finish_assets()` waits for all
pending loads. `renderer.sky_enabled = False` clears to the fog colour instead of drawing the sky.

### Views: Split Screen, Minimaps, Mirrors
What `on_render` draws is drawn once for every `View` added in it (#528). Without any for the window, the camera of
`set_camera` fills it as always.

```python
def on_init(self):
    self.map = mge.Texture2D.create_render(256, 256)

def on_render(self):
    r = self.renderer
    ...  # draw_mesh
    for player, camera in enumerate(self.cameras):  # Entities with Transform and Camera
        view = mge.View()
        view.set_split(2, player)
        view.set_entity(self, camera)
        r.add_view(view)
    above = mge.View(target=self.map, layers=1)
    above.set_entity(self, self.map_camera)
    r.add_view(above)
    r.draw_image(self.map, 10, 10, 128, 128)
```
`r.draw_layers = 2` puts the next draws in another layer, so that only views with that bit in `layers` show them. For a mirror:
`view.set_mirror(eye, center, right, up)`, with half the width and half the height as vectors, and the texture on a flat box.

### glTF Models & Animation
```python
def on_init(self):
    model = mge.Model.load("models/hero.glb")  # Raises EngineError; also Model.load_memory(bytes)
    self.hero = model.instantiate()  # Drawn every frame, with shadows, until its root entity is destroyed
    self.world.get(self.hero.entity, mge.Transform).position = mge.Vec3(0, 0, -3)
    self.world.get(self.hero.find_node("Hand"), mge.Transform)  # Any node by name
    # One clip: self.hero.play("Walk", loop=True, speed=1.2); self.hero.stop()

    # Or a state machine of clips, shared by any number of instances
    a = mge.AnimatorController()
    a.add_parameter("speed")
    a.add_parameter("hit", mge.AnimatorParameter.TRIGGER)
    idle = a.add_state("Idle", model.find_clip("Idle"), model.clip_duration("Idle"))
    run = a.add_state("Run", model.find_clip("Run"), model.clip_duration("Run"))
    a.add_event(run, 0.25, "step")
    a.add_condition(a.add_transition(idle, run, duration=0.2), "speed", mge.AnimatorCondition.GREATER, 0.1)
    a.add_condition(a.add_transition(run, idle, duration=0.2), "speed", mge.AnimatorCondition.LESS, 0.1)
    self.hero.attach(a)

def on_update(self, dt):
    self.hero.set_float("speed", self.speed)
    if "step" in self.hero.events:  # Of the last step
        self.audio.play(self.footstep)
```

A model stays loaded while it has instances, so the game may drop its `Model`; `model.destroy()` releases it and
destroys them. Headless apps get the node tree and clips, so animation logic can be tested without a GPU.

Characters can act over it (#541–#550): gestures, faces, mouths, where they look and go, hair that swings, and clips of your own.
```python
hero.basic_gestures("head", "shoulder_l", "shoulder_r")  # nod, shake, tilt, shrug; load_gestures for others
hero.gesture("nod")
hero.face_from_model()                                   # Morph targets of ARKit or Oculus; or load_face(".face.json")
hero.feel("angry", 0.6)
hero.speak(mge.VisemeTrack.load("vo/ana_1.visemes.json"))  # `mge lipsync`; or from_text("Who told you that?")
hero.set_attention()                                     # Finds the head; or set_attention("Head")
hero.look_at("door", door, priority=1)                   # An entity, or point=mge.Vec3(...)
hero.look_away("door")
hero.add_springs("hair")                                 # Those joints swing; add_spring("tail_1", chain) for one
hero.add_spring_bone_collider("neck", "head", 0.1)       # And don't go through the body
hand = hero.joint("hand_r")                              # A Transform in the world: for what it holds

stage = mge.StageSet()                                   # Marks, and set_floor(navmesh)
stage.set_mark("bench", mge.Vec3(0, 0, -2), yaw=0, pose="sit")
hero.set_staging("Idle")
hero.set_gait("walk", "Walk")
hero.set_staging_pose("sit", "SitDown", "Sitting", "StandUp")
hero.walk_to_mark(stage, "bench")                        # Until staging_seconds_left is 0

# Each frame: a clip over the animation, from the chest on
hero.clear_overlay()
hero.overlay_clip("Wave", self.time.elapsed, joint="chest", blend=mge.LayerBlend.ADDITIVE)
```

### Particles
```python
def on_init(self):
    self.fire = mge.ParticleEmitter(mge.ParticlePreset.FIRE, self)  # SPARKS, FIRE, SMOKE, EXPLOSION, RAIN
    self.fire.position = mge.Vec3(0, 0, -3)

    desc = mge.ParticleEmitterDesc.preset(mge.ParticlePreset.SMOKE)  # Or ParticleEmitterDesc()
    desc.rate, desc.shape = 30, mge.EmitterShape.CONE
    desc.color_over_life = [(0.0, mge.Vec4(1, 1, 1, 1)), (1.0, mge.Vec4(1, 1, 1, 0))]  # Up to 4 keys
    self.trail = mge.ParticleEmitter(desc, self)
    self.trail.attach(self.player)  # Follows its Transform
```
- The app steps its emitters after `on_update` and draws them as billboards in the 3D pass **while the Python object
  lives**: keep a reference, drop it to remove the particles. Without an app, call `update(dt)` yourself.
- `burst(n)`, `play()`, `stop()` (living particles finish), `clear()`, `alive_count`, `emitting`, `finished`.
- `ParticleEmitter(desc, self, gpu=True)` simulates them on the GPU, for tens or hundreds of thousands. There
  `emitter.collision` (`enabled`, `bounce`, `friction`, `thickness`, `dies`) makes them hit what the camera sees, and
  `alive_count` is an upper bound. Without a GPU it is a normal emitter (`on_gpu` tells).

### Decals
```python
def on_init(self):
    self.renderer.set_decal_material("hole", mge.DecalMaterial(albedo=self.hole_texture))

def shoot(self, hit):
    hole = self.world.create()  # A bullet hole on whatever is there
    self.world.add(hole, mge.decal_transform(hit.point, hit.normal, angle=30))
    self.world.add(hole, mge.Decal("hole", size=mge.Vec3(0.1, 0.1, 0.1), lifetime=20))
```
A decal colours the surfaces inside its box (#524). With a lifetime, its entity is destroyed when it ends.

### Terrain
```python
def on_init(self):
    self.ground = mge.Terrain(1025, 1025, origin=mge.Vec3(-512, 0, -512), app=self)
    self.ground.add_noise(seed=7, height=30, size=400)
    self.ground.apply_rules([mge.TerrainRule(1, min_slope=35)])  # Rock where it is steep
    self.ground.set_layer(0, color=mge.Vec3(0.2, 0.4, 0.1))
    self.ground.set_layer(1, albedo=self.rock, triplanar=True)
    body = self.world.create()
    self.world.add(body, mge.Transform())
    self.world.add(body, self.ground.rigid_body())  # For PhysicsWorld.step

def on_render(self):
    self.renderer.draw_terrain(self.ground)
```
Ground as a grid of heights (#525), with less detail in the distance. `raise_ground`, `flatten`, `smooth` and `paint` change it
while the game runs, `move_capsule` walks a character over it, and `set_heights` takes a NumPy array.

### Water and reflections
```python
def on_init(self):
    self.renderer.set_post(mge.PostSettings())  # What is under the water needs it, also with every effect off
    self.sea = mge.Water(wave_height=0.4, wave_direction=mge.Vec2(1, 0.3))
    self.surface = self.renderer.create_plane(200, 200, columns=200, rows=200)
    room = self.world.create()
    self.world.add(room, mge.Transform(position=mge.Vec3(0, 3, 0)))
    self.world.add(room, mge.ReflectionProbe(size=mge.Vec3(10, 6, 12)))  # For the models in it
    self.renderer.set_screen_reflections(mge.ScreenReflections())
    return True

def on_render(self):
    t = self.time.elapsed
    self.renderer.draw_water(self.surface, self.sea, t)
    boat_height = self.sea.height_at(4, 2, t)
```
Water bends and dims what is under it (#526). Models with smooth PBR materials, terrain with `pbr` and water take their reflections
from what is in view, then from the smallest probe around them, then from the sky.

### Volumetric fog
```python
def on_init(self):
    self.renderer.set_volumetric_fog(mge.VolumetricFog(density=0.04, height_falloff=0.3, noise=0.6))
    return True
```
The sun, through its shadows (`set_shadows`), and the local lights are seen in it as shafts and halos (#527).
`set_volumetric_fog(None)` turns it off.

### 2D lights
```python
self.lighting = mge.Lighting2D(ambient=mge.Vec3(0.1, 0.12, 0.2))

def on_render(self):
    self.lighting.clear()
    self.lighting.add_light(mge.Light2D(range=250), self.torch)
    self.lighting.add_tiles(self.solid_rows, tile_size=mge.Vec2(32, 32))  # These cast shadows
    self.renderer.set_lighting_2d(self.lighting, self.camera)
    self.renderer.draw_sprite(self.hero, position, mge.Vec2(32, 32), normal_map=self.hero_normals)
    self.renderer.set_lit(False)  # The HUD
```
Point and spot lights, soft shadows and normal maps for what is drawn in 2D (#529). `Texture2D.create_normal_map` makes a normal
map of a picture whose bright parts stand out. `lighting.light_at(point)` tells how much light there is, also in headless apps
(after `build(min, max)`).

### 2D characters on skeletons
```python
def on_init(self):
    rig = mge.Rig.load("rigs/fox_ske.json")  # DragonBones; rig.clips, rig.skins
    self.picture = mge.Texture2D.load(rig.texture)
    self.fox = mge.RigPlayer(rig)
    return True

def on_update(self, dt):
    self.place = mge.RigPlace(self.position, scale=mge.Vec2(self.facing, 1))
    self.fox.play("run" if self.running else "idle")  # Blends when it changes
    if self.greets:
        self.fox.play("wave", layer=1)  # Over it, until it ends
    self.fox.set_goal("head", self.place.to_local(self.mouse), facing=1.3, max_turn=0.6)
    self.fox.update(dt)
    if self.fox.fired("step"):
        self.step_sound()

def on_render(self):
    self.renderer.draw_rig(self.picture, self.fox, self.place)
```
Also `set_skin`, `set_piece`, `set_color`, and `joint(name, place)` for what it holds (#534).

### UI Toolkit
```python
def on_render(self):
    with self.ui.frame():  # Headless: ui.frame(width, height)
        with self.ui.panel("menu", width=260, anchor=mge.Anchor.CENTER):
            self.ui.label("Options")
            self.sound = self.ui.toggle("Sound", self.sound)
            self.volume = self.ui.slider("Volume", self.volume, 0, 1, step=0.1)
            self.name = self.ui.text_field("Name", self.name, max_length=16)
            with self.ui.row():
                if self.ui.button("Play"):
                    self.start()
                if self.ui.button("Quit") or self.ui.back_pressed:
                    self.request_stop()
```
- Rebuilt every frame in `on_render`; toggles, sliders and text fields take the current value and return the new one. Ids
  are the labels (`"Play##menu"` shows "Play"). Mouse, arrows / D-pad, Enter / Space / South, Escape / East.
- The `with` forms are `begin`/`end`, `begin_panel`/`end_panel`, `begin_row`/`begin_column`/`end_layout`. A panel's 0
  width or height fits its content; `x`/`y` move it from its anchor. Calls outside a frame raise `EngineError`.
- Also `spacer(px)`, `progress_bar(fraction, "50%")`, `scale`, `wants_mouse` and `wants_text_input` (the game should ignore
  clicks / letter keys), `command_count`. In headless tests, drive it with `input.inject_key`,
  `input.inject_gamepad_button` and `input.inject_text`.

### Networking (headless)
```python
server = mge.NetServer(mge.NetTransport.udp(7777), max_clients=4)
client = mge.NetClient(mge.NetTransport.udp())
client.connect("127.0.0.1:7777", now)

# Every step, with any clock that only goes forward
server.update(now)
for event in server.events():  # Since the last call: CONNECTED, DISCONNECTED (reason), MESSAGE (data: bytes)
    if event.type == mge.NetEventType.MESSAGE:
        server.send(event.client, b"got " + event.data)  # Up to 1024 bytes; RELIABLE unless told otherwise
client.update(now)
client.send(b"hello", mge.NetChannel.UNRELIABLE)
```
- `server.broadcast(data)`, `kick(client)`, `clients`; `client.state`, `id`, `rtt_ms`, `disconnect()`. Both sides need the same
  `protocol_id`.
- **`mge.NetSimulator(seed)`**: `endpoint(port)` instead of UDP, `set_conditions(latency_ms, jitter_ms, loss, duplicate)`,
  `advance(dt)`, `now`. Deterministic: use it in tests.
- **Replication** mirrors entities of the server's world in each client's:
  ```python
  # Both sides: the same components and the same input function
  replication = mge.ReplicationServer(self.world, server, ["Transform", "Health"])  # Default: Transform
  replication.set_input(lambda entity, data, dt: move(entity, data, dt))
  replication.replicate(player, owner=event.client)  # None: nobody predicts it
  replication.update(now, dt)  # In on_fixed_update. Updates the server too; then read server.events()

  mirror = mge.ReplicationClient(self.world, client, ["Transform", "Health"])
  mirror.set_input(...)
  mirror.update(now, dt, input_bytes)  # Sends the input and predicts mirror.owned_entity
  mirror.interpolate(now)  # In on_update, before drawing: smooths everyone else
  ```
  Python component classes need `world.register_component` (see Scenes). An empty input sends nothing. An exception in the
  input function is raised by `update()`.

### Rigid bodies
The engine's own solver, always present and headless. Bodies are the entities with a `Transform` (their center) and a `RigidBody`:
```python
physics = mge.PhysicsWorld(gravity=mge.Vec3(0, -28, 0), substeps=4)
crate = world.create()
world.add(crate, mge.Transform(position=mge.Vec3(0, 5, 0)))
world.add(crate, mge.RigidBody.box(mge.Vec3(0.5, 0.5, 0.5), mass=20))  # Also sphere, capsule and static_mesh

physics.step(world, dt, voxels)  # In on_fixed_update; voxels (a VoxelWorld) is optional

body = world.get(crate, mge.RigidBody)
body.apply_impulse(mge.Vec3(50, 0, 0), point=hit, transform=world.get(crate, mge.Transform))
```
- The factories make bodies that rotate; `mge.RigidBody()` only moves (`rotates = False`) and is cheaper. Mass 0 = static, or a
  platform when it has a velocity.
- Level geometry: `mge.RigidBody.static_mesh(mge.CollisionMesh(positions, indices))`.
- Also `velocity`, `angular_velocity`, `friction`, `restitution`, `linear_damping`, `angular_damping`, `grounded`.
- Bodies at rest sleep (`sleeping`, `physics.sleeping_count`) and cost almost nothing until something disturbs them. Tune it with
  `physics.sleep_velocity` (0 = never) and `sleep_delay`, or per body with `can_sleep`; `wake()` is rarely needed.
- Joints hold two bodies together where they are, or one to the world (`None`):
  ```python
  hinge = mge.JointDesc(mge.JointType.HINGE)  # Also FIXED, SLIDER, BALL, CONE, DISTANCE
  hinge.anchor, hinge.axis = mge.Vec3(0, 1, 0), mge.Vec3(0, 1, 0)  # World space
  hinge.min_limit, hinge.max_limit = 0.0, 1.6
  joint = physics.add_joint(world, door, None, hinge)
  physics.set_motor(joint, True, 2.0)
  ```
  See also `joint_position`, `broken_joints` (with `break_force`), `remove_joint` and `shift_origin` (floating origin).

### Vehicles
A rigid body with a `mge.Vehicle` next to it, that `PhysicsWorld.step` drives:
```python
world.add(car, mge.RigidBody.box(Vec3(0.9, 0.35, 2.1), 1200))  # Points to -z
world.add(car, mge.Vehicle.car(track=1.6, wheelbase=2.6, height=-0.1, wheel_radius=0.35))
vehicle = world.get(car, mge.Vehicle)
vehicle.throttle, vehicle.steer = 1, 0.2  # Also brake and handbrake; each fixed step
physics.step(world, dt, voxels)
pose = vehicle.wheel_pose(0, world.get(car, mge.Transform))  # A Transform, to draw it
```
- `vehicle.wheels` is a list of copies of its `VehicleWheel`s: to change them, assign it again. `set_grip(grip, wheel=None)` changes
  the grip while it drives. `speed`, `grounded_wheels` and each wheel's `skid`, `spin`, `load` and `ground` are its state.
- `body.add_force(force, point=None, transform=None)` pushes any body during the next step.
- `physics.raycast(world, origin, direction, max_distance, ignore=None, voxels=None)` → `BodyRaycastHit` (`entity`, None = voxels;
  `point`, `normal`, `distance`) or None.

### Ropes and cloths
A `mge.SoftBody` on an entity of its own, which needs no Transform, that `PhysicsWorld.step` moves:
```python
flag = mge.SoftBody.cloth(Vec3(0, 3, 0), right=Vec3(1.5, 0, 0), down=Vec3(0, -1, 0), columns=25, rows=17)
for row in range(flag.rows):
    flag.pin(flag.particle(0, row))  # To the world, or pin(particle, world, entity)
entity = world.create()
world.add(entity, flag)
physics.wind = Vec3(9, 0, 2)

sheet = mge.Mesh.create_dynamic()  # Then in each on_render
sheet.update_soft_body(world.get(entity, mge.SoftBody), alpha, color=Vec4(0.8, 0.1, 0.1, 1))
self.renderer.draw_mesh(sheet, mge.Mat4())
```
- `SoftBody.rope(start, end, particles, length=0, radius=0.03, mass=1)` hangs down if it's longer than the distance.
- `stretch`, `stiffness`, `shear`, `drag`, `damping` and `friction` say what it's made of. `positions` is a list of copies.
- They collide with voxels, bodies and characters but don't push them.

### 2D rigid bodies
Boxes, circles, capsules and convex polygons in the xy plane, y down. Bodies are the entities with a `Transform`, a `Collider2D` and a
`RigidBody2D`; a solid collider without a body is a static obstacle:
```python
physics = mge.PhysicsWorld2D(gravity=mge.Vec2(0, 35), unit=1)  # unit: size of a common body, 32 or so in pixels
physics.set_tiles([[mge.Tile2D.EMPTY] * 20] * 8 + [[mge.Tile2D.SOLID] * 20])  # Rows from the top

ball = world.create()
world.add(ball, mge.Transform(position=mge.Vec3(3, 0, 0)))
world.add(ball, mge.Collider2D.circle(0.5))  # Also box, capsule and polygon; rotates=False keeps them straight
world.add(ball, mge.RigidBody2D(mass=2))

physics.step(world, dt)  # In on_fixed_update
hit = physics.raycast(mge.Vec2(3, 0), mge.Vec2(0, 1), 10)  # hit.entity is None on a tile
```
- `Collider2D.is_trigger` only detects: read `physics.trigger_events` after each step. Also `layer`, `mask`, `one_way`, `offset`.
- `RigidBody2D.apply_impulse(impulse, point, collider, transform)` hits it at a point of the world.
- Joints: `physics.add_joint(world, a, b, mge.Joint2DDesc(mge.Joint2DType.REVOLUTE, anchor=…))`, also `WELD` and `DISTANCE`, with
  `set_motor`, `joint_angle` and `broken_joints`.

### Jolt Physics (optional)
Rigid bodies with joints, and ragdolls. Only in builds with the module: `pip install . -C cmake.define.MGE_WITH_JOLT=ON`;
elsewhere `mge.jolt_available()` is `False` and `JoltWorld()` raises `EngineError`.
```python
physics = mge.JoltWorld(gravity=mge.Vec3(0, -9.81, 0))
physics.add_body(mge.JoltBodyDesc(motion=mge.JoltMotion.STATIC, half_extents=mge.Vec3(20, 0.5, 20)), mge.Vec3(0, -0.5, 0))
ball = physics.add_body(mge.JoltBodyDesc(mge.JoltShape.SPHERE, radius=0.25, mass=2), mge.Vec3(0, 5, 0))
hinge = physics.add_joint(ball, None, mge.JoltJointDesc(mge.JoltJointType.HINGE, anchor=mge.Vec3(0, 6, 0), axis=mge.Vec3(0, 0, 1)))
physics.step(dt)
position, rotation = physics.transform(ball)
hit = physics.raycast(mge.Vec3(0, 10, 0), mge.Vec3(0, -1, 0))  # JoltRayHit (body, distance, point, normal) or None
```
- Bodies and joints are `int`s. Also `velocity`, `set_velocity`, `set_transform`, `add_impulse`, `add_force`, `joint_position`,
  `joint_is_broken` (with `break_force`), `remove_body`, `remove_joint`.
- **On entities**: `physics.set_body(world, entity, desc)`, then `physics.step_world(world, dt)` in `on_fixed_update` creates
  the body, steps and writes the `Transform`; destroying the entity removes it. `body_of(world, entity)` → `int | None`.

### Procedural Audio & SFX
- **`mge.Sample`**:
  - `Sample.create_sfx(mge.SfxPreset.COIN, seed=0)`
  - `Sample.create_sfx_custom(sfx_params)`
  - `Sample.load_wav("path/to/sound.wav")`
  - `.frame_count`, `.rms`, `.channels`, `.sample_rate`, `.is_alive`, `.destroy()`
- **Presets (`mge.SfxPreset`)**: `JUMP`, `COIN`, `HURT`, `EXPLOSION`, `POWER_UP`, `CLICK`.
- **Playback (`mge.Audio`)**:
  - `audio.play(sample, gain=1.0, pan=0.0)`
  - `audio.play_sfx(mge.SfxPreset.JUMP)`
  - `audio.play_song("track_name", fade_seconds=0.0)`
  - `audio.set_master_volume(vol)`, `audio.set_sfx_volume(vol)`, `audio.set_music_volume(vol)`, `audio.set_mute(bool)`

### Voxel Engine
- **`mge.BlockRegistry`**:
  - `id = reg.register_block("dirt", mge.BlockDesc(is_solid=True, is_opaque=True))`
  - `reg.name(id)`, `reg.is_solid(id)`, `reg.is_opaque(id)`, `reg.find("name")`, `BlockRegistry.AIR`.
- **`mge.VoxelWorld(registry, generator=None)`**:
  - `generator` supports two forms:
    - **Whole-chunk (recommended for performance)**: `generate_chunk(cx, cy, cz) -> bytes | bytearray | array('H') | memoryview` (a callable returning a buffer/sequence, or an object with a `.generate_chunk(cx, cy, cz)` method). Invoked once per 16×16×16 chunk instead of 4,096 Python calls. Expects 4,096 block IDs in flat chunk order (`x` fastest, then `z`, then `y`: index `(y * 16 + z) * 16 + x`).
    - **Per-block (convenience)**: `generator(x, y, z) -> block_id`, invoked 4,096 times per chunk (higher Python call overhead; best for small prototypes).
  - `world.get_block(x, y, z) -> block_id`
  - `world.set_block(x, y, z, block_id)`
  - `world.load_chunk(cx, cy, cz)`
  - `hit = world.raycast(origin, direction, max_dist=50.0)` -> `RaycastResult` (`hit`, `point`, `block_pos`, `normal`, `distance`, `block_id`).

### Crash Reports
```python
folder = mge.user_data_path("Studio", "Snake") + "/crashes"
mge.install_crash_reports(folder, "Snake 1.0")  # As early as possible
mge.set_crash_note("level", "7")
```
When the program dies, a text file there has the reason, the stack, the last log messages and these notes (#539): with the
traceback of a Python exception that nobody caught, or for a crash in native code. `mge.find_crash_reports(folder)` lists them,
the newest first; `mge.write_crash_report(reason)` writes one for an error that the game catches.

### Platform Services
```python
services = mge.PlatformServices(
    directory=mge.user_data_path("Studio", "Game") + "/services",  # When Steam isn't there
    achievements=[mge.Achievement("rich", title="Rich", stat="coins", goal=100)],
    steam_app_id=480,  # Yours; 0 = Steam isn't tried
)
services.add_to_stat("coins")  # At 100 the achievement unlocks by itself
request = services.request_scores("lap", mge.ScoreView.AROUND_PLAYER)

services.update(dt)  # Each frame
for event in services.events:
    if event.kind == mge.ServiceEventKind.ACHIEVEMENT_UNLOCKED and not services.has_overlay:
        show_toast(event.name)
    elif event.request == request and event.ok:
        table = [(s.rank, s.player, s.score) for s in event.scores]
```
Also `unlock`, `submit_score`, `write_file`/`read_file` (bytes that follow the player), `set_presence` and `open_overlay` (#538). The
wheels are built without Steam: for it, build from source with [its SDK](BUILDING.md#steam).

### Touch and gestures
```python
def on_update(self, dt):
    for gesture in self.input.gestures:  # Of fingers that aren't on the UI
        if gesture.type == mge.GestureType.SWIPE:
            self.turn(gesture.direction)  # (1, 0) right, (0, -1) up...
    self.zoom *= self.input.touch_transform.scale  # Pinch

def on_render(self):
    self.ui.begin(width, height)
    if self.input.last_device == "touch":
        self.move = self.ui.touch_stick("move", 0, height / 2, width / 2, height / 2)  # -1 to 1
        if self.ui.touch_button("Jump", width - 120, height - 120, 96, 96):
            self.jump()
    self.ui.end()
```
`input.touches` has the fingers themselves. At the desk, `MGE_MOUSE_TOUCH=1` makes a finger of the mouse, and two with Ctrl (#536).

### Video
```python
def on_init(self):
    self.intro = mge.Video.open("videos/intro.mpg")  # MPEG-1 with MP2 sound; see docs/ASSETS.md
    return True

def on_update(self, dt):
    self.intro.update(dt)
    if self.intro.ended:
        self.start_game()

def on_render(self):
    if self.intro.texture:
        self.renderer.draw_image(self.intro.texture, 0, 0, *self.viewport)
```
Also `play`, `pause`, `seek`, `loop`, `volume`, `time` (for subtitles), `size`, and `pixels` (#532).

### Fonts
```python
def on_init(self):
    self.title = mge.Font.load("fonts/title.json")  # Made by `mge font Title.ttf`: sharp at any size
    self.ui.set_font(self.title, 22)                # All widgets and subtitles
    return True

def on_render(self):
    effects = mge.TextEffects(outline=3, shadow=mge.Vec2(4, 5), shadow_softness=3)
    width, height = self.title.measure("The Bridge", 96)
    self.renderer.draw_text("The Bridge", x - width / 2, y, color=mge.Vec4(1, 0.8, 0.2, 1),
                            font=self.title, size=96, effects=effects)
```
A `.ttf` or `.otf` works, too, for texts of about the `size` it is loaded with (#533).

### Accessibility
```python
def on_init(self):
    self.ui.text_scale = 1.5
    self.ui.set_high_contrast(True)
    self.set_color_vision(mge.ColorVision(mge.ColorDeficiency.DEUTAN))  # simulate=True: as they see it
    self.subtitles.say("Ash", "The bridge is out.")  # For as long as it takes to read
    self.subtitles.caption("Thunder", delay=2)
    return True

def on_render(self):
    self.ui.begin(width, height)
    self.subtitles.draw()
    self.ui.end()
```
`mge.SubtitleTrack.load("intro.srt")` with `subtitles.follow(track, seconds)` for videos and cutscenes; `mge.contrast_ratio(a, b)` and
`mge.apply_color_vision(vision, color)` to choose colours (#535).

### Replays
```python
def on_init(self):
    self.random = random.Random(self.replay.value("seed", time.time_ns()))  # The recorded one when it plays

def on_update(self, dt):
    self.replay.add_state(self.score, self.snake)  # Compared after each frame, for state outside of entities
```
`MGE_RECORD=bug.replay python game.py` records what the player does, and `MGE_REPLAY=bug.replay python game.py` does it again and
tells the first frame where something else happened (#537). From the game: `app.replay.record(path)` and
`app.replay.play(path, real_time=True)` in `on_init`.

### Localization & Dialogue (headless)
- **`mge.Localization()`**: CSV tables (`key,en,es,…`).
  - `loc.load_csv(text)`, `loc.load_csv_file("text/strings.csv")` (asset root, packs first; `EngineError` when malformed)
  - `loc.set_language("es")`, `loc.language()`, `loc.tr(key)`, `loc.tr_plural(key, count)` (`key.one/.few/.other`, `{n}`)
- **`mge.Dialogue(script)`** / **`Dialogue.load("dialogue/intro.yarn")`**: the Yarn subset of ADR 0009 (`EngineError` with
  "line N: …" on a syntax error).
  - `d.start(node)`, `d.advance()` → `mge.DialogueStep` (`Line`, `Options`, `Command`, `End`), `d.current_step()`,
    `d.running`, `d.current_node`, `d.has_node(node)`, `d.visit_count(node)`
  - Lines: `d.line_text()`, `d.line_speaker()` (empty for narration), `d.line_id()`, `d.line_tags()`
  - Options: `d.option_count()`, `d.option_text(i)`, `d.option_available(i)`, `d.options()`, `d.choose(i)` then `advance()`
  - Commands (`<<name args>>`, the game's): `d.command_name()`, `d.command_arg_count()`, `d.command_arg(i)`, `d.command_args()`
  - Variables: `set_number/set_bool/set_string`, `get_number/get_bool/get_string` (`$name` without the `$`)
  - `d.set_localization(loc)` (kept alive by the dialogue; `None` turns it off), `state = d.save()`, `d.restore(state)`

### Tweens, Sequences & Events
- **Easing**: `mge.ease(mge.Ease.OUT_QUAD, t)` (`LINEAR`, `IN_/OUT_/IN_OUT_` + `QUAD`, `CUBIC`, `SINE`, `EXPO`, `BACK`,
  `BOUNCE`; `IN_ELASTIC`, `OUT_ELASTIC`).
- **Tweens** (app clock): `id = app.tween(from_, to, duration, on_update=None, on_complete=None, ease=Ease.LINEAR,
  delay=0, plays=1, yoyo=False, unscaled=False)`; `on_update(value)` runs every frame and `on_complete()` once, after the
  final value (`plays=-1` = forever, never completes). `app.cancel_tween(id)`, `app.tween_active(id)`, `app.tween_count`.
- **`mge.Sequence(app=None)`**: chain `wait(s)`, `call(fn)`, `during(s, fn(t))`, `wait_until(cond)`, `set_loop(bool)`, then
  `play()` / `stop()`; `finished`, `playing`. With an app it advances every frame after `on_update`; without one, call
  `update(dt)` yourself.
- **Events**: `sub = app.subscribe(type, fn(type, payload: bytes))`, `app.unsubscribe(sub)`, `app.emit(type, payload=b"")`
  (queued, delivered after `on_update`), `app.publish(type, payload)` (right away). Payloads are bytes (use `struct`).
- An exception raised in any of these callbacks stops the app, and `app.run()` raises it. Tweens, subscriptions and
  sequence steps are dropped when the app shuts down, so bound methods of the app don't keep it alive.

### Attributes & Modifiers (headless)
```python
stats = mge.Attributes()
stats.define("maxHealth", 100)
stats.define("health", 100, min=0, max_from="maxHealth")
stats.define("strength", 10)
world.add(hero, stats)

stats = world.get(hero, mge.Attributes)
stats.add_modifier("strength", mge.ModifierOp.ADD, 5, source="sword")                 # Until remove_modifiers("sword")
stats.add_modifier("strength", mge.ModifierOp.PERCENT, 0.2, duration=10, source="potion")
stats["strength"]           # (10 + 5) * 1.2 = 18
stats.change("health", -30) # Damage; returns how much there was room for
app.on_attribute_change(lambda entity, name, before, after: ...)
```
- A value is (base + every `ADD`) × (1 + every `PERCENT`) × each `MULTIPLY`; an `OVERRIDE` replaces it; then come the limits.
- The application makes time go by in each fixed step. Without one, call `stats.update(dt)`.
- `world.save_scene` keeps all of it. `stats.attributes` and `stats.modifiers` list what there is.

### Abilities & Effects (headless)
What they cost and do is JSON (see [the module](../src/mge/gameplay/README.md) and `mge validate`):
```python
magic = app.abilities
magic.load("spells.abilities.json")      # Or magic.add(json_text), on top of the file
abilities = mge.Abilities()
abilities.grant("fireball")
world.add(hero, abilities)               # Next to its mge.Attributes, which costs and effects change

if magic.cast(hero, "fireball", enemy) == mge.AbilityCheck.COOLDOWN: ...
magic.apply(enemy, "burning", source=hero)   # Without an ability: a trap, a projectile
world.get(enemy, mge.Abilities).has_tag("status.burning")
app.on_ability_event(lambda event: print(event.kind, event.name, event.entity))
```
- `magic.can_cast`, `cancel`, `status` (charges and cooldown for a HUD), `remove`, `remove_tagged`, `remove_id`.
- `Abilities` has `known`, `casting`, `cast_time`, `cast_left`, `effects` (name, source, stacks, time left) and its own tags.

### Items & Inventories (headless)
What items are is JSON (see [the module](../src/mge/gameplay/README.md) and `mge validate`):
```python
items = app.items
items.load("game.items.json")            # Or items.add(json_text), on top of the file
bag = mge.Inventory(20)                  # Slots
bag.add_equipment("hand", accepts="weapon")
world.add(hero, bag)                     # Next to its mge.Attributes, which equipment changes

items.give(hero, "potion", 3)            # How many there was room for
items.equip(hero, slot)                  # Returns the equipment slot, or None
items.use(hero, slot)                    # Its effects are those of app.abilities
items.move(chest, 0, hero, 5)            # What a drag & drop does
items.item("sword").data["price"]        # The game's own data
app.on_item_event(lambda event: print(event.kind, event.item, event.count))
```
- `items.take`, `discard`, `split`, `unequip`, `sort`, `room`, `weight`; `give(..., instance=entity)` for one that isn't like the others.
- `Inventory` has `slots` (item, count, instance, name, accepts, equips), `count`, `find`, `len(bag)` and `bag[i]`.

### Quests (headless)
What quests there are is JSON (see [the module](../src/mge/gameplay/README.md) and `mge validate`):
```python
quests = app.quests
quests.load("game.quests.json")          # Or quests.add(json_text), on top of the file
quests.start("wolves")
quests.report("killed", "wolf")          # Something happened
quests.set("shepherd_dead", True)        # How something is
quests.complete("wolves", "revenge")     # What only the game knows
for name in quests.started:
    quest = quests.quest(name)
    print(quest.title, [(o.title, o.state, o.count, o.times) for o in quest.objectives])
app.on_quest_event(lambda event: print(event.kind, event.quest, event.objective))
```
- `can_start`, `fail`, `reset`, `state(quest, objective="")`, `get`, and `save()` / `restore(text)`.
- In a `Dialogue`: `quests.share_with_dialogue(talk)` before it starts, and `quests.run_command(talk)` at `DialogueStep.Command`, for
  `<<quest start wolves>>` and `<<if $quest_wolves == "done">>`.

### Strategy toolkit (headless)
Fog of war, choosing units on the screen, and orders for groups (see [the module](../src/mge/gameplay/README.md#strategy-games)):
```python
grid = dict(origin=(-32, -32), cell_size=0.5)
fog = mge.FogOfWar(128, 128)
orders = mge.GroupOrders(128, 128, costs, **grid)       # As for find_grid_path
selection = mge.Selection(team=0)

world.add(soldier, mge.NavAgent(max_speed=4))
world.add(soldier, mge.Selectable(0.5, team=0))
world.add(soldier, mge.FogViewer(8, team=0))

view = app.screen_view
units = selection.box(world, view, corner, mouse)       # Or click, kind_at; store and recall for groups
orders.move(world, units, view.ground(mouse), mge.Formation.WEDGE)

orders.step(world, dt)                                  # In on_fixed_update
fog.update(world, **grid)
fog.visible((40, 12), team=0)
```
- `FogPicture.update(fog, team, dt)` and `.pixels` are the fog as an RGBA picture.
- `world.get(soldier, mge.UnitOrders)` has `moving`, `places` and `hold`, once it had an order.

### Camera Rigs
- **`input.action_label("Jump")`**, **`ui.action_glyph("Jump")`**, **`ui.draw_action_glyph("Jump", x, y, height)`**: the control of
  an action on the device that was used last, as a word ("E", "Cross") or a picture (#548).
- **`mge.Spline(points, closed=False)`**: a smooth way through points, by metres (#547): `length`, `at(distance)`,
  `direction(distance)`, `nearest(point)`.
- **`mge.CameraNoise.handheld(strength=1, seed=0)`**: a camera in somebody's hands: `position, rotation = noise.apply(seconds,
  position, rotation)` just before drawing. `mge.apply_camera_shake(position, rotation, strength, seconds)`: after a blow.
- **`mge.ThirdPersonCamera(config=ThirdPersonConfig(), yaw_degrees=-90, pitch_degrees=-15)`**: orbit camera (yaw -90 looks
  towards -Z). `ThirdPersonConfig` fields: `pivot_offset`, `shoulder_offset`, `distance`, `min_/max_distance`,
  `min_/max_pitch`, `sensitivity`, `zoom_speed`, `invert_y`, `follow_/rotation_/zoom_smoothing` (<= 0 snaps).
  - `cam.update(dt, target, look_x=0, look_y=0, zoom=0)` (mouse deltas; `zoom` + = in), `cam.snap(target)`
  - `cam.position`, `cam.look_direction`, `cam.yaw`, `cam.pitch`, `cam.flat_forward()`, `cam.right()` (XZ, for moving the
    character relative to the view), `cam.view()`, `cam.set_angles(yaw, pitch)`, `cam.set_distance(d)`, `cam.config`
  - `cam.apply(app, entity=None)`: sets the app's view (and a 60° projection if none was set); optionally writes the
    entity's `Transform`.
- **`mge.ChaseCamera(config=ChaseConfig())`**: follows a vehicle from behind. `cam.update(dt, position, rotation, velocity)`,
  `cam.snap(position, rotation)`, `cam.look_back`, `cam.position`, `cam.fov`, `cam.view()`, and `cam.apply(app, entity=None)`, which also
  sets the projection.
- **`mge.Camera2D(viewport_width=1280, viewport_height=720)`**: world units, `position` = view centre, `zoom` = screen
  pixels per unit, y down. Fields `position`, `zoom`, `rotation`, `viewport`, `pixel_perfect`;
  `set_follow(dead_w, dead_h, half_life)` + `follow(target, dt)`, `set_bounds(enabled, min_x, min_y, max_x, max_y)`,
  `shake(intensity, duration, seed=1)` + `update(dt)`, `shaking`, `world_to_screen(p)`, `screen_to_world(p)`.

### Navigation (headless)
- **`mge.NavMesh(positions: list[Vec3], indices: list[int], max_slope_degrees=45)`** (Y up, CCW triangles):
  `triangle_count`, `region_count`, `add_link(start, end, bidirectional=False, cost=-1, user_id=0, max_snap_distance=1)`
  (index or -1), `find_path(start, end, max_snap_distance=2, max_expanded=65536, shortcut=True)` → `NavPath` (`points`,
  `links` (-1 or the link taken), `found`, `length`), `raycast(start, end, max_snap_distance=1)` → `NavRaycastHit`
  (`hit`, `fraction`, `position`), `find_nearest(point, max_distance)` → `Vec3 | None`.
- **`mge.find_grid_path(width, height, costs, start, goal, allow_diagonal=True, cut_corners=False, max_expanded=100000, uniform_cost=False)`**:
  A* over row-major `costs` (`<= 0` = blocked) → `[(x, y), …]` (start and goal included; `[]` when there is no path).
  `uniform_cost`: free cells all cost 1 (Jump Point Search, much faster around large obstacles).
- **`mge.FlowField(width, height, costs, goals, …same options)`**: `distance(x, y)` (`inf` when unreachable),
  `next(x, y)` → `(x, y) | None`, `direction(x, y)`, `sample(x, y)` (smooth, in cell units).
- **`mge.GridHierarchy(width, height, costs, chunk_size=32, allow_diagonal=True, cut_corners=False)`** (#518): a large grid
  that many paths are searched on; `find_path(start, goal)`, `connected(a, b)`, `set_cost(cell, cost)` + `update()`.
- **`mge.NavVolume(size, solid=b"", origin=Vec3(0, 0, 0), cell_size=1, agent_radius=0)`** (#518): the free space of a box of
  cells, for what flies or swims. `solid`: bytes or a list with a value per cell, x first, then y, then z (NumPy:
  `array.tobytes()` of shape `(z, y, x)`); `NavVolume.from_triangles(size, positions, indices, …)`; `find_path(start, end)` →
  `NavPath`, `raycast(start, end)`, `is_free(point)`, `set_solid(cell, solid)` + `update()`.

### Scenes & Large Worlds
- **Scenes** (`mge-scene` JSON, ADR 0007): `world.save_scene(path)`, `world.load_scene(path)` → the new entities in file
  order, and `world.scene_to_json()` / `world.scene_from_json(text)`. Entities are added; nothing is removed.
- **Python components in scenes**: `world.register_component(cls, name=None, factory=None)`. A default instance (`cls()`, or
  `factory()`) names the fields: its public attributes. Their values give the types: `bool`, `int`, `float`, `str`,
  `Vec2/3/4`, `Quat`, `Entity` (remapped on load), and lists / dicts of plain values. Give an entity field the default
  `mge.Entity()`, not `None`. Unregistered classes aren't saved.
  ```python
  @dataclass
  class Health:
      current: float = 100.0
      last_attacker: mge.Entity = field(default_factory=mge.Entity)

  world.register_component(Health)
  world.save_scene("save.json")
  ```
- **`mge.FloatingOrigin(threshold=512, granularity=64)`**: world position = `origin` (doubles) + local (float).
  `update(focus, world=None)` → the shift it applied to the world's root `Transform`s (subtract it from your own local
  positions) or `None`; `to_world(local)` → `(x, y, z)`, `to_local((x, y, z))` → `Vec3`, `origin`, `rebase_count`.
- **`mge.CellStreamer(world, origin, loader, cell_size=256, load_radius=512, unload_radius=640, vertical=False,
  max_loads_per_update=4)`**: `loader(x, y, z)` returns the cell's scene (text or dict, positions relative to the cell's
  minimum corner) or `None` when it is empty. `update(focus)` every frame, `flush(focus)` to load everything now,
  `resident_count`, `entity_count`, `cell_entities(x, y, z)`. `update()` raises an exception of the loader; the streamer
  does nothing once its world is gone.

---

## 5. Development & Testing

### Running Tests
Execute the pytest suite:
```bash
PYTHONPATH=bindings/python pytest bindings/python/tests
```

### Type Stub Generation
Update the static type stubs when C++ bindings change:
```bash
PYTHONPATH=bindings/python python3 -m nanobind.stubgen -m mge._mge -O bindings/python/mge
```
Verify stubs match checked-in `.pyi` files.
