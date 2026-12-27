# C#

`bindings/csharp` contains C# bindings over the engine's stable C API (`mge_c`, ADR 0006). They need .NET 8+.

| Project | What |
|---|---|
| `Mge` | Two layers in one library:<br>• `Interop.Native`: source-generated `[LibraryImport]` declarations.<br>• The safe API, which needs no `unsafe` in user code:<br>&nbsp;&nbsp;– `App.Run(Config, Game)` with overridable callbacks `Init`, `FixedUpdate`, `Update`, `Render` and `Shutdown`.<br>&nbsp;&nbsp;– `App` methods for input (actions, axes, mouse delta, cursor lock, gamepads: buttons, axes, sticks, rumble, gamepad bindings, last device, test injection), entities, `Transform`, typed runtime components, scenes, rendering (`SetLighting`, sky time of day), 2D text, rects, outlines and lines, and audio (sounds, songs, master/SFX/music volume, mute).<br>&nbsp;&nbsp;– `Mesh.Cube/Sphere/Plane/Cylinder`.<br>&nbsp;&nbsp;– glTF models (#383): `Model.Load/LoadMemory`, clips, `Instantiate`, `App.FindNode`; animation players (`PlayAnimation`, `StopAnimation`, `AnimationTime`) and `AnimatorController` (parameters, states, events, transitions, conditions) with `App.AttachAnimator`, parameter setters, current state and events.<br>&nbsp;&nbsp;– Rendering setup (#383): `Texture` (`Load`, `LoadAsync`, `FromRgba`, `State`, `Size`), `App.DrawTextured` / `Image`, `PostSettings` (`Default`, `Modern`) with `SetPost` and `ResetHistory` (#523), `PointLight` / `SpotLight` components, `ShadowSettings` with `SetShadows`, `SetGpuDriven` (#521), decals (#524: `SetDecalMaterial`, `PlaceDecal`, `SetDecal`, `DecalMaterial`, `Decal`), terrain (#525: `Terrain`, `TerrainRule`, `TerrainLayer`), water and reflections (#526: `DrawWater`, `Water`, `ReflectionProbe`, `SetScreenReflections`), volumetric fog (#527: `SetVolumetricFog`, `VolumetricFog`), 2D lights (#529: `Lighting2D`, `SetLighting2D`, `Sprite`), crash reports (#539: `CrashReports`), replays (#537: `Replay`), fingers and gestures (#536: `TouchInput`), platform services (#538: `PlatformServices`), characters that act (#541–#545: `Actor`: `Feel`, `Gesture`, `Speak`, `LookAt`, `OverlayClip`…; `VisemeTrack`; #550: `AddSprings`, `Joint`; #546: `StageSet`, `WalkTo`, `TurnTo`…; #547: `Spline`, `CameraNoise`), which control to press (#548: `ActionLabel`, `UiActionGlyph`, `UiDrawActionGlyph`), 2D characters on skeletons (#534: `Rig`, `RigPlayer`, `App.Rig`), video files (#532: `Video`), fonts (#533: `Font`, `TextEffects`), accessibility (#535: `Subtitles`, `Accessibility`), sky (`SetSkyEnabled`, `TimeOfDay`, `SetDayLength`, `SetSkyAutoLighting`, `GetLighting`), asset packs and load progress.<br>&nbsp;&nbsp;– Dialogue (#383): `Localization` (`LoadCsv`, `Language`, `Tr`, `TrPlural`) and `Dialogue` (Yarn subset: `Advance` → `DialogueStep`, lines, options, commands, variables, visits, `Save`/`Restore`, `Localization` property).<br>&nbsp;&nbsp;– UI toolkit (#383): `UiBegin`/`UiEnd`, panels (`UiBeginPanel`, `UiBeginPanelAnchored`), rows, columns, spacers, labels, buttons, `ref` toggles/sliders/text fields, progress bars, back/mouse/text-input queries.<br>&nbsp;&nbsp;– Cameras and effects (#383): `Camera` component (`SetCameraComponent`…), `ParticleEmitter` (presets or `ParticleParams`), `ThirdPersonCamera` (+ `ThirdPersonConfig`, `Apply`) and `Camera2D`.<br>&nbsp;&nbsp;– Basics (#383): time (`FixedDelta`, `Alpha`, `Elapsed`, `FrameCount`, `SetTimeScale`), `ActionReleased`, `InjectKey`, `CharacterController` / `RigidBody` components, `Has/RemoveTransform`, `Mesh.Upload`, `Ease.Apply`, `Sound.Custom/LoadWav/Rms`, and `BlockRegistry` + `VoxelWorld` (delegate generator).<br>&nbsp;&nbsp;– Rigid bodies that rotate (#507): `PhysicsWorld` (`Step`, `SetBody`, `GetBody`, `SetVelocity`, `ApplyImpulse`), `BodyDesc.Box/Sphere/Capsule/StaticMesh`, `CollisionMesh`; joints (#509): `JointDesc.For(JointType)`, `AddJoint`, `SetMotor`, `JointPosition`, `BrokenJoints`.<br>&nbsp;&nbsp;– 2D rigid bodies (#510): `PhysicsWorld2D` (`SetTiles`, `Step`, `Raycast`, `TriggerEvents`, `SetBody`, `ApplyImpulse`, joints), `Body2DDesc.Box/Circle/Capsule/Polygon`, `Joint2DDesc`.<br>&nbsp;&nbsp;– Vehicles (#511): `Vehicle` (`Set`, `CarWheels`, `SetInput`, `SetGrip`, `GetState`, `GetWheel`), `VehicleDesc`, `VehicleWheel`, `ChaseCamera`; `PhysicsWorld.AddForce` and `Raycast`.<br>&nbsp;&nbsp;– Ropes and cloths (#512): `SoftBody` (`SetRope`, `SetCloth`, `Pin`, `Positions`, `UpdateMesh` into a `Mesh.Dynamic`), `SoftBodyDesc`; `PhysicsWorld.SetWind`.<br>&nbsp;&nbsp;– Attributes and modifiers (#513): `Attributes` (`Define`, `Value`, `Change`, `AddModifier`, `RemoveModifiers`, `OnChange`), `AttributeDesc`, `Modifier`.<br>&nbsp;&nbsp;– Abilities and effects (#514): `Abilities` (`Load`, `Add`, `Grant`, `Cast`, `Cancel`, `Status`, `Apply`, `Remove`, `Effects`, `HasTag`, `OnEvent`), `AbilityCheck`, `AbilityEvent`.<br>&nbsp;&nbsp;– Items and inventories (#515): `Items` (`Load`, `Add`, `Info`, `OnEvent`), `Inventory` (`AddSlots`, `AddEquipment`, `Slots`, `Give`, `Take`, `Move`, `Split`, `Equip`, `Use`, `Sort`, `Weight`), `ItemEvent`.<br>&nbsp;&nbsp;– Quests (#516): `Quests` (`Load`, `Add`, `Start`, `Report`, `Set`, `Complete`, `Fail`, `State`, `Info`, `Save`, `Restore`, `RunCommand`, `OnEvent`), `QuestEvent`.<br>&nbsp;&nbsp;– Strategy (#517): `FogOfWar`, `FogViewer`, `ScreenView`, `Selection`, `Selectable`, `GroupOrders`, `MoveOptions`, `NavAgent`.<br>&nbsp;&nbsp;– Navigation (#383): `NavMesh` (`Build`, `FindPath` → `NavPath`, `Raycast`, `FindNearest`, `AddLink`), `GridPath.Find`, `FlowField` with `NavQueryOptions` / `GridPathOptions`; large grids and flying (#518): `GridHierarchy`, `NavVolume`.<br>&nbsp;&nbsp;– Split screen, minimaps and mirrors (#528): `View`, `Texture.Render`, `App.AddView`, `App.SetDrawLayers`.<br>&nbsp;&nbsp;– `Mesh` / `Sound` resource handles, released by `Dispose` or the finalizer.<br>&nbsp;&nbsp;– `MgeException` for C API errors, and `MathF4` matrix helpers. |
| `Mge.Tests` | Headless xunit tests. |
| `Hello` | A window with a spinning cube, text and a sound. |

## Build and run

Build the shared C library:

```bash
cmake --preset release -DMGE_BUILD_C_SHARED=ON -DMGE_PIC=ON
```

```bash
cmake --build --preset release --target mge_c_shared
```

```bash
export MGE_C_LIB_DIR=$PWD/build-release/src/mge/c
```

Then, from `bindings/csharp`:

```bash
cd bindings/csharp
```

```bash
dotnet run --project Hello
```

```bash
dotnet test
```

`MGE_C_LIB_DIR` tells `Mge` where to load `libmge_c` from. Without it, the normal native library search applies, so an installed library or one next to the app also works. In `Hello`, Space plays a coin sound and Esc quits; `MGE_MAX_FRAMES=n` stops it after n frames.

## Rules

- **Callbacks are never garbage-collected.** They are static `[UnmanagedCallersOnly]` functions, and the game object is pinned by a `GCHandle` for the whole run.
- **Exceptions never cross into C.** An exception in a callback stops the app, and `App.Run` rethrows it (as the inner exception) after the engine has shut down cleanly.
- **`App` is only valid inside a callback.** Keeping it and using it later throws `ObjectDisposedException`.
- **Main thread, one app at a time.** The tests disable xunit parallelism for this reason.
- **Dispose GPU and audio resources in `Game.Shutdown`.**
- **Tween and event delegates are kept until they end, are cancelled or unsubscribed, or the app shuts down.** A `Sequence` owns its step delegates; disposing it stops the sequence first.
- **Dispose networking objects in reverse order of creation:** replication, then the session, then its transport, then the simulator (`using var` does this).
- **Components are `unmanaged` structs** with sequential layout. `GetComponent` returns a copy; `UpdateComponent` passes a `ref`.

## CI

The `csharp` job builds the shared library and runs:
- `dotnet build`;
- `dotnet test`;
- `Hello` for 60 frames offscreen.
