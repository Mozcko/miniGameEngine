# src/mge/video/  →  target `mge_video` (optional, `-DMGE_VIDEO=ON`, the default)

Video files in games (#532): intros, cutscenes, or a television in the scene. Headless: it needs only `mge_core` and
[`mge_synth`](../synth/README.md). A game links it with `MODULES … video`; the others don't grow.

| File | Purpose |
|------|---------|
| `VideoPlayer.h/.cpp` | Plays a file: decodes on the job system, sends the sound to the mixer and has the picture of the moment |
| `VideoTexture.h` | That picture as a `Texture2D`. Only a header, for those that link `mge_graphics`, too |
| `VideoDecoder.h/.cpp` | Below: the pictures of a file one by one, exact jumps, and its sound as a `StreamDecoder` |

```cpp
mge::VideoPlayer video; // Members
mge::VideoTexture screen;

mge::VideoSettings settings{&jobs(), &audio->mixer()};
video.open("videos/intro.mpg", settings);      // onInit; also from packs

if (video.update(dt)) { /* a new picture */ }  // onUpdate
if (video.ended() || skip) video.close();
subtitles.follow(&track, float(video.time()));

screen.update(gpu->device(), video);           // onRender, outside of render passes
ui.image(&screen.texture(), {0, 0}, size);     // Or a material's emissiveTexture
```
`onShutdown`: `video.close()` and `screen = {}`.

## Files
MPEG-1 video with MP2 sound in a program stream. It is old and larger than today's formats, but its patents have expired, and it
decodes anywhere with one small library. To convert:

```bash
ffmpeg -i in.mp4 -c:v mpeg1video -q:v 4 -c:a mp2 -b:a 128k -f mpeg out.mpg
```
Lower `-q:v` is better and larger (2 to 8). Rates have to be those of MPEG-1: 23.976, 24, 25, 29.97, 30, 50, 59.94 or 60 (`-r 30`). One stream of each;
sound of any rate is resampled. In doubt, `ffplay` shows it as the engine will.

## How it works
- **The sound sets the pace.** `time()` is what the mixer has played (`AudioStream::playedFrames`), and `update()` shows the last
  picture that is due. If the game is slow, pictures are skipped; they never drift apart. Without sound, without an audio device
  or once the sound has ended, time is the sum of `dt`.
- **Decoding** is one job per picture, up to `framesAhead` in advance (each takes width × height × 4 bytes), and one that fills
  the ring of the sound. Without `jobs`, `update()` does it.
- **Jumps** are exact: from the last key frame before, decoding what is between. With ffmpeg's default of one each 12 frames
  that takes a few milliseconds; `-g 250` files take longer.
- **Loops** restart both, without a gap longer than a picture.
- With `MGE_DETERMINISTIC=1` (snapshots, replays), `update()` decodes and time is that of `dt`: each frame of the game has the same
  picture in every run.
- **Broken files** end the video or show a wrong picture, never more: the decoder was fuzzed with ASan and UBSan.

The decoder is [pl_mpeg](https://github.com/phoboslab/pl_mpeg) by Dominic Szablewski (MIT), in `third_party/pl_mpeg` with fixes that
its README lists. Tests: `tests/video` (a clip with a number in each frame and a beep each second). Example:
[`examples/drive_in`](../../../examples/drive_in/DriveInApp.cpp).
