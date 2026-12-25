# `mge_narrative` – narrative and investigative toolkit (#405, ADR 0014)

Headless (links `mge_core`, `mge_physics` and `mge_gltf` only; no SDL or GPU), opt-in and C++ only: it is exempt from
the C API and binding parity of M14 (see [ADR 0014](../../../docs/adr/0014-narrative-module-and-cpp-focus.md)).
Built in every configuration, including `-DMGE_BUILD_MODULES=OFF`; tests in `tests/narrative` (`mge_narrative_tests`).

Link it with `mge_add_game(<name> ... MODULES ... narrative)` or `target_link_libraries(<target> PRIVATE mge::narrative)`.
`<mge/mge.h>` includes its headers when it is linked (`MGE_HAS_NARRATIVE`).

| File | Contents |
|---|---|
| `Narrative.h/.cpp` | `kDataFormatVersion` (version of the module's JSON formats), `moduleName()` |
Planned (epic #405): framed room camera zones (#411), `ClueJournal` / `AcousticStealth` / `ActionPrompt` (#412),
hotspots and inspection (#414), `ChapterManifest`, `StorySave` and
Planned (epic #405): `ClueJournal` / `AcousticStealth` / `ActionPrompt` (#412),
`ShotDirector` and the Yarn command bridge (#413), hotspots and inspection (#414), `ChapterManifest`, `StorySave` and
`NarrativeTrace` (#415), glTF node conventions (#416); vertical slice `examples/noir_room` (#417).
| `ChapterManifest.h/.cpp` | `ChapterManifest` (`*.chapter.json`, format `mge-chapter`: id, order, protagonist, `entryRequires`/`exitProvides` flags, `canonicalDefaults`, beats, yarn/scene paths), `checkContinuity` (#415) |
| `StorySave.h/.cpp` | `StorySave` over `SaveFile`: semantic `ChapterState` checkpoints (chapter, beat, flags, game data; missing flags backfilled from `canonicalDefaults`, game `SaveMigration`s) and `QuickSave`s tagged with `contentHash(parts)` that fall back to their checkpoint when the content changed (#415) |
| `NarrativeTrace.h/.cpp` | `NarrativeTrace`: bounded ring of story events (Yarn variables/lines, camera cuts, hotspot rejections, audio cues) as JSON lines with the `MGE_LOG_FORMAT=json` keys (#415) |
Planned (epic #405): framed room camera zones (#411), `ClueJournal` / `AcousticStealth` / `ActionPrompt` (#412),
`ShotDirector` and the Yarn command bridge (#413), hotspots and inspection (#414), glTF node conventions (#416); vertical slice `examples/noir_room` (#417).
| `Hotspot.h/.cpp` | `Hotspot` component, `selectHotspot` (dual gate: player proximity + facing cone, then the framed camera's line of sight; per-candidate rejection reasons), `projectToScreen` (#414) |
| `PropInspect.h/.cpp` | Close-up inspection: clamped orbit/zoom, pages, sub-hotspots picked on the rotated prop's `MeshCollider` (#414). Drawn with `mge::InspectRenderer` (mge_graphics) |
| `SceneConvention.h/.cpp` | glTF node conventions (#416): `CAM_<shot>`, `ZONE_CAM_<shot>`, `ZONE_REVERB_<preset>`, `HS_<id>`, `LIGHT_<name>`, `SPAWN_<name>` + `__option` suffixes → `parseSceneConvention`, `instantiateSceneConvention`, `addConventionShots` |
| `DevShotDumper.h/.cpp` | Dev free camera, zone/frustum/hotspot-ray overlays (`DebugSegment`s for `DebugDraw::line`), copyable shot / node-name / sub-hotspot snippets (#416) |
| `ShotDirector.h/.cpp` | `ShotDirector`: shot manifests (`*.shots.json`, format `mge-shots`, schema `docs/schemas/shots.schema.json`: shots with camera, FOV, easing, letterbox, grade preset and light cues; grade presets; timelines of verbs) driven with `Tween`/`Sequence`; `handleCommand` bridges Yarn `<<shot>>`, `<<cut>>`, `<<grade>>`, `<<wait>>`, `<<sfx>>`, `<<voice>>`, `<<timeline>>`, `<<letterbox>>`, `<<light>>` (`blocking()` holds the dialogue, frames keep running); `takeEvents()` for sound/voice/lights/unknown verbs; live reload from `ShotManifestAsset` (`registerShotManifestLoader`). `ShotGrade` mirrors `ColorGrade` (#413) |
| `CameraZone.h/.cpp` | `CameraZone` component (shot, priority, cut/blend, exit margin) on trigger `Collider`s; `CameraZoneDirector::update(registry, collision, subject, camera, dt)` picks the active zone with hysteresis and writes the camera's `Transform` + `Camera::fovY` (#411) |
| `MovementLatch.h/.cpp` | `MovementLatch::update(input, cameraRotation, cut)` → world XZ move that keeps the previous camera's basis across a cut until the input is released or re-aimed; `setWorldMove(controller, move, input)` for `CapsuleCharacterController` (#411) |
| `ClueJournal.h/.cpp` | `ClueJournal`: clue and deduction definitions (optional protagonist filter), `discover`, order-independent `combine`, `availableDeductions`, progress as JSON (`toJson/fromJson`) (#412) |
| `AcousticStealth.h/.cpp` | `AcousticStealth`: noises (`emit`) vs masking sources (power sum, inverse-square, optional occlusion callback) at sensors with a dB margin; suspicion → `Heard`/`Alert`/`Calmed` events, `thresholdFor` (#412) |
| `ActionPrompt.h/.cpp` | `ActionPrompt`: press / hold / mash QTEs on `StateMachine` + `Timer` (window, retries, retry delay) → `PromptOutcome` per `update(dt, input)` (#412) |

Planned (epic #405): `ChapterManifest`, `StorySave` and `NarrativeTrace` (#415); vertical slice `examples/noir_room` (#417).
