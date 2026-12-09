# nav_dungeon – navmesh chase (#209)

Red enemies chase the blue player through a dungeon. The level is a triangle mesh; `mge::NavMesh` is built from it
(walkable triangles only, so wall sides drop out and wall tops become separate islands). Every enemy re-plans its path
to the player a few times per second (staggered) and walks it.

| File | What |
|---|---|
| `DungeonLogic.h/.cpp` | Headless and deterministic: `generateLayout` (rooms + two-tile corridors), `buildDungeonMesh` (floor quads + wall blocks, colours in the vertices), `flattenGltf` (any glTF level in world space), `DungeonSim` (navmesh, player with wall sliding via `NavMesh::raycast`, autopilot, enemies on `findPath` + `advanceAlongPath`, catches and respawns). Tested in `tests/examples/test_nav_dungeon.cpp`. |
| `DungeonApp.cpp` | Drawing (MeshRenderer, `DebugDraw` paths, HUD) and input. |

Level: procedural by default (no files). `NAV_DUNGEON_MODEL=path/to/level.glb` uses a glTF level instead; the player
starts at the centre of its bounds and snaps to the nearest walkable triangle.

**Guard (#210)**: a yellow guard patrols the last three rooms (`Guard.h`: `StateMachine` Patrol | Alert{Chase, Search} +
`Perception` with walls blocking its view). Its sight cone turns red when it spots you; it chases along navmesh paths,
searches where it last saw you and returns to patrol. The HUD shows its state.

Controls: **WASD** / left stick move (idle → the player wanders on autopilot), **F3** shows the paths, **Esc** quits.

Run: `cmake --build --preset dev --target run-nav_dungeon`. Smoke test: 120 frames offscreen.
