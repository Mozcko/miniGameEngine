# `mge_narrative` – narrative and investigative toolkit (#405, ADR 0014)

Headless (links `mge_core`, `mge_physics` and `mge_gltf` only; no SDL or GPU), opt-in and C++ only: it is exempt from
the C API and binding parity of M14 (see [ADR 0014](../../../docs/adr/0014-narrative-module-and-cpp-focus.md)).
Built in every configuration, including `-DMGE_BUILD_MODULES=OFF`; tests in `tests/narrative` (`mge_narrative_tests`).

Link it with `mge_add_game(<name> ... MODULES ... narrative)` or `target_link_libraries(<target> PRIVATE mge::narrative)`.
`<mge/mge.h>` includes its headers when it is linked (`MGE_HAS_NARRATIVE`).

| File | Contents |
|---|---|
| `Narrative.h/.cpp` | `kDataFormatVersion` (version of the module's JSON formats), `moduleName()` |
| `ChapterManifest.h/.cpp` | `ChapterManifest` (`*.chapter.json`, format `mge-chapter`: id, order, protagonist, `entryRequires`/`exitProvides` flags, `canonicalDefaults`, beats, yarn/scene paths), `checkContinuity` (#415) |
| `StorySave.h/.cpp` | `StorySave` over `SaveFile`: semantic `ChapterState` checkpoints (chapter, beat, flags, game data; missing flags backfilled from `canonicalDefaults`, game `SaveMigration`s) and `QuickSave`s tagged with `contentHash(parts)` that fall back to their checkpoint when the content changed (#415) |
| `NarrativeTrace.h/.cpp` | `NarrativeTrace`: bounded ring of story events (Yarn variables/lines, camera cuts, hotspot rejections, audio cues) as JSON lines with the `MGE_LOG_FORMAT=json` keys (#415) |
| `Hotspot.h/.cpp` | `Hotspot` component, `selectHotspot` (dual gate: player proximity + facing cone, then the framed camera's line of sight; per-candidate rejection reasons), `projectToScreen` (#414) |
| `PropInspect.h/.cpp` | Close-up inspection: clamped orbit/zoom, pages, sub-hotspots picked on the rotated prop's `MeshCollider` (#414). Drawn with `mge::InspectRenderer` (mge_graphics) |
| `SceneConvention.h/.cpp` | glTF node conventions (#416): `CAM_<shot>`, `ZONE_CAM_<shot>`, `ZONE_REVERB_<preset>`, `HS_<id>`, `LIGHT_<name>`, `SPAWN_<name>` + `__option` suffixes → `parseSceneConvention`, `instantiateSceneConvention`, `addConventionShots` |
| `DevShotDumper.h/.cpp` | Dev free camera, zone/frustum/hotspot-ray overlays (`DebugSegment`s for `DebugDraw::line`), copyable shot / node-name / sub-hotspot snippets (#416) |
| `ShotDirector.h/.cpp` | `ShotDirector`: shot manifests (`*.shots.json`, format `mge-shots`, schema `docs/schemas/shots.schema.json`: shots with camera, FOV, easing, letterbox, grade preset and light cues; grade presets; timelines of verbs) driven with `Tween`/`Sequence`; `handleCommand` bridges Yarn `<<shot>>`, `<<cut>>`, `<<grade>>`, `<<wait>>`, `<<sfx>>`, `<<voice>>`, `<<timeline>>`, `<<letterbox>>`, `<<light>>` (`blocking()` holds the dialogue, frames keep running); `takeEvents()` for sound/voice/lights/unknown verbs; live reload from `ShotManifestAsset` (`registerShotManifestLoader`). `ShotGrade` mirrors `ColorGrade` (#413) |
| `Cutscene.h/.cpp` | `Cutscene`: cutscenes as data (`*.cutscene.json`, format `mge-cutscene`, schema `docs/schemas/cutscene.schema.json`): sections with tracks `camera`, `animation`, `transform`, `morph`, `value`, `sound`, `line`, `dialogue`, `visemes`, `emotion`, `gesture` and `event`; shots and grades as in `ShotDirector`, inline or from a `.shots.json`. `parseCutscene`, `loadCutscene`, `registerCutsceneLoader` (#541) |
| `CutscenePlayer.h/.cpp` | `CutscenePlayer` (member or component + `addCutsceneSystem`): what it shows depends only on the section and the time, so playing, `seek` and `skip` end the same. `bind(actor, entity)`, `setCamera` (left as the game had it), `setDialogue(&runner)`: waits at a dialogue, and `<<section name>>` says what comes after it; `takeEvents()` for sounds, lines and events (#541). Actors with a `LipSync` say their lines, by the letters or with the track `visemes` (#542); those with a `Face` feel what the track `emotion` says, and in between what the dialogue does (#543). The track `gesture` plays those that the `BodyGestures` of an actor knows; one that isn't over when the section ends goes on (#544) |
| `DialogueStage.h/.cpp` | `DialogueStage`: characters act what a dialogue says. `bind(name, entity)`, `update(registry, runner)`: tags `#emotion:angry[:0.6]` for the `Face` of the speaker, `#gesture:nod[:0.6]` for its `BodyGestures` (#544), and its `LipSync` from the text or from `voice(line)`; `handleCommand`: `<<emotion Ana sad 0.5>>`, `<<gesture Ana nod>>` (#543) |
| `CameraZone.h/.cpp` | `CameraZone` component (shot, priority, cut/blend, exit margin) on trigger `Collider`s; `CameraZoneDirector::update(registry, collision, subject, camera, dt)` picks the active zone with hysteresis and writes the camera's `Transform` + `Camera::fovY` (#411) |
| `MovementLatch.h/.cpp` | `MovementLatch::update(input, cameraRotation, cut)` → world XZ move that keeps the previous camera's basis across a cut until the input is released or re-aimed; `setWorldMove(controller, move, input)` for `CapsuleCharacterController` (#411) |
| `ClueJournal.h/.cpp` | `ClueJournal`: clue and deduction definitions (optional protagonist filter), `discover`, order-independent `combine`, `availableDeductions`, progress as JSON (`toJson/fromJson`) (#412) |
| `AcousticStealth.h/.cpp` | `AcousticStealth`: noises (`emit`) vs masking sources (power sum, inverse-square, optional occlusion callback) at sensors with a dB margin; suspicion → `Heard`/`Alert`/`Calmed` events, `thresholdFor` (#412) |
| `ActionPrompt.h/.cpp` | `ActionPrompt`: press / hold / mash QTEs on `StateMachine` + `Timer` (window, retries, retry delay) → `PromptOutcome` per `update(dt, input)` (#412) |

Vertical slice: [`examples/noir_room`](../../../examples/noir_room) (#417) plays every piece together (hotspots, shot
director, clue journal, acoustic stealth, prop inspection, timed choices, StorySave checkpoints).
