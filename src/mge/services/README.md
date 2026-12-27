# src/mge/services/  →  target `mge_services`

What a store gives a game (#538): achievements, statistics, leaderboards, files in the cloud, presence and overlay. The game uses one
interface, and behind it is Steam or a folder of this machine. Headless: it needs only `mge_core`. A game links it with
`MODULES … services`.

| File | Purpose |
|------|---------|
| `PlatformServices.h/.cpp` | The interface, and what is the same for all: goals, events, checks of names, when to save |
| `LocalServices.cpp` | A folder: `services.json` and `files/`. For games without a store, for development and for tests |
| `SteamServices.cpp` | Steamworks. Only with `-DMGE_STEAMWORKS_SDK=<folder>` ([how to build with it](../../../docs/BUILDING.md#steam)) |
| `NoSteam.cpp` | What there is instead without the SDK: `createSteamServices` says why it fails |

```cpp
mge::PlatformServicesDesc desc;                       // onInit
desc.directory = mge::userDataPath("Studio", "Game") / "services";
desc.achievements = {{"first_win", "First win", "Win a race"},
                     {"rich", "Rich", "Find 100 coins", "coins", 100}}; // Unlocks by itself
desc.steamAppId = 480;                                // Yours; 0 = Steam isn't tried
m_services = mge::createPlatformServices(desc);       // Never null

m_services->addToStat("coins", 1);                    // While playing
m_services->unlock("first_win");
m_request = m_services->requestScores("lap", mge::ScoreView::AroundPlayer);

m_services->update(dt);                               // onUpdate, always
for (const mge::ServiceEvent& event : m_services->events()) {
    using Kind = mge::ServiceEvent::Kind;
    if (event.kind == Kind::AchievementUnlocked && !m_services->hasOverlay())
        showToast(m_services->findAchievement(event.name)->title);
    if (event.request == m_request && event.ok) m_table = event.scores;
    if (event.kind == Kind::OverlayShown) pause();
}
```

- **Achievements.** With a list in `desc.achievements`, an unknown id is an error (`false` and a warning), so a typo shows up without
  Steam, too. Without a list, every id is taken as good.
- **Statistics** are numbers with a name. On Steam they must be declared on its site, as integers or floats of 32 bits.
- **Scores.** `submitScore` and `requestScores` return a number and the answer comes later as an event with it, also locally. Each player
  has one entry, the best. Locally, `setPlayerName` says who plays now, for several on one machine.
- **Files.** `writeFile("saves/slot1.sav", data)`: small ones that follow the player. The names use `/`, and those that some system
  can't have (`..`, `C:x`, `a\b`) are refused everywhere.
- **Saving.** `update` saves a while after a change, and at once after an achievement; the destructor saves what is missing. The local
  `services.json` is written to another file and renamed; one that can't be read is kept as `services.json.bad`. It is plain text: who
  wants to cheat on their own machine can.
- **Replays and tests.** An empty `directory` keeps nothing on disk.

Only one `PlatformServices` of Steam can exist at a time. Tests: `tests/services/`. Those of the Steam one run against a small
imitation of the SDK written for them (`tests/services/fake_steam`), as the real one isn't in this repository.
