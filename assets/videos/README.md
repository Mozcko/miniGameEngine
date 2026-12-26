# assets/videos/

| File | Source |
|------|--------|
| `race.mpg` | 9 s of `examples/racing` on autopilot, 320×180 at 30 fps, with `songs::platformerTheme` (#532): captured with `MGE_CAPTURE` and encoded with `ffmpeg -c:v mpeg1video -c:a mp2` |
| `race.vtt` | Its subtitles |

Used by `examples/drive_in` and the tests of the bindings. MPEG-1 with MP2 sound is what `mge::VideoPlayer` plays; to convert
others see [docs/ASSETS.md](../../docs/ASSETS.md#video-532).
