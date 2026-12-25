# noir_room – narrative vertical slice (#417)

A rainy detective's office at night, built only from code (ADR 0004): someone has bugged the desk lamp. Search
it while the holoscreen's news masks the noise, find the frequency hidden in the notebook, put the two together
and decide what to do before the timer runs out. It exercises the narrative module (M15) end to end.

| File | What |
|---|---|
| `NoirRoomRules.h/.cpp` | The rules (`noir::NoirRoom`), headless and deterministic: Yarn script and shot manifest embedded, hotspots, clue journal and deduction, acoustic stealth, prop inspection, timed choices, StorySave checkpoints. Tested in `tests/examples/test_noir_room.cpp`. |
| `NoirRoomApp.cpp` | The view: procedural room and street, lamp spot light with shadows, moonlight, rain, ShotDirector framing / grade / letterbox, dialogue box with a countdown, close-up inspection (`InspectRenderer` + depth of field), synthesized sounds. |
| `snapshots.json` | Visual regression frames (`mge snapshot`, CTest `snapshot: noir_room`) at 16:9 and 16:10. |

What each engine piece does here:

- **Hotspots** (`narrative::selectHotspot`): window, holoscreen, lamp and notebook; gate 1 is distance and facing,
  gate 2 is the framed camera's line of sight (the desk blocks it).
- **ShotDirector**: framed camera cuts while walking (`wide`, `desk_wide`), dialogue framings, the opening and
  reveal cutscenes as timelines, colour grades (`night`, `noir`, `alarm`, `dawn`) fed to `PostProcess`, letterbox.
- **AcousticStealth**: handling the lamp makes a 52 dB noise at the bug; the holoscreen's broadcast masks it.
  Without it the bug's suspicion climbs and the listener cuts the line (a different branch of the story).
- **PropInspect**: the lamp (tip it over to see the bug glued under the base) and the notebook (two pages; the
  circled number is a sub-hotspot of page 2), picked with a view ray against the prop's own `MeshCollider`.
- **ClueJournal**: clues `rain`, `bug`, `frequency`; the `listening_post` deduction starts the final scene.
- **Timed choices**: options with a `#timeout` tag get a countdown (6 s); the rules pick that option when it ends.
- **StorySave**: checkpoints at the beats `start`, `found_bug` and `solved` (flags + journal), in the user data folder.

Controls: WASD / left stick walk, E / South use, Space / Enter / click advance and choose. Inspecting: drag (or the
sticks / WASD) turns the prop, click examines, Tab / North turns the page, Esc / RMB / East puts it down.
`NOIR_ROOM_DEMO=1` plays the case by itself; `NOIR_ROOM_SIZE=1280x800` sets the window size; `mge capture --frames n`
saves frames and quits.
