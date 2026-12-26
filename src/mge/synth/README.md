# src/mge/synth/  →  target `mge_synth`

**Procedural audio on the CPU, headless** (`mge_core` only). It is always built, including in the
core‑only and ThreadSanitizer CI jobs, so everything here is tested without a sound device.
[`mge_audio`](../audio/README.md) plays it on the device. Programs that link it see
`MGE_HAS_SYNTH`, and `<mge/mge.h>` then includes it.

| File | Contents |
|------|----------|
| `Sample.h` | `Sample` (float frames, mono or stereo interleaved), `SampleId`, `kAudioChannels` = 2, `kDefaultSampleRate` = 48 000 |
| `Oscillator.h/.cpp` | `Waveform` (sine, square with pulse width, saw, triangle, noise, 8‑bit loop noise), `Oscillator`, `midiToHz` |
| `Envelope.h/.cpp` | `Adsr`, `Envelope` (linear ADSR) |
| `Filter.h/.cpp` | `FilterMode`, `Filter` (state‑variable low/high/band‑pass with resonance) |
| `Delay.h/.cpp` | `DelaySettings`, `Delay` (stereo echo, buffer reserved up front) |
| `Reverb.h/.cpp` | `ReverbSettings` (roomSize, damping, wet, dry, width), `Reverb` (Freeverb-style: 8 combs + 4 all-passes per channel, scaled to the sample rate; `process(stereo, frames)` in place, no allocations) |
| `Instrument.h` | `Instrument`: how a note sounds (wave, ADSR, filter, gain, pan, vibrato, pitch slide, delay send) |
| `Mixer.h/.cpp` | `Mixer`, `ToneDesc`, `AudioBus`, `VoiceHandle`, `MixerStats`, `panGains`, `softClip` |
| `Sfx.h/.cpp` | `SfxParams`, `renderSfx`, `sfx::` presets (jump, coin, hurt, explosion, powerUp, click), `randomize`, `mutate` |
| `Music.h/.cpp` | `NoteEvent`, `Pattern`, `parsePattern`, `noteFromName`, `Song`, `songs::` (example songs) |
| `Offline.h/.cpp` | `renderOffline`, `writeWav` (16‑bit PCM, no deps), `analysis::` (rms, peak, frequency, tone amplitude, spectral centroid, onsets) |
| `SpeechAnalysis.h/.cpp` | `analyseSpeech(samples, channels, rate, {text, language})` → `VisemeTrack`: what a mouth does during a recorded voice (#542) |

## Format
Float32 in [−1, 1], stereo interleaved (L, R, L, R…), 48 kHz by default (a `Mixer` constructor
argument). Samples must already be at the mixer's rate (`AudioModule::loadWav` converts).

## `Mixer` (#46)
- **Game thread:**
  - `playTone`, `playSample(id, gain, pan)` and `stopAll` push POD commands into a lock‑free
    `SpscQueue` (`<mge/core/SpscQueue.h>`, 255 entries). They return false when the queue is full;
    the command is dropped and counted in `stats().droppedCommands`.
  - `addSample(Sample)` → `SampleId` registers a sound in a fixed bank of 256.
  - `setMasterVolume(0..1)` and `setMuted` are atomics.
- **Audio thread:** `render(out, frames)` applies the queued commands, mixes the voices, applies the
  master gain (a linear ramp to the new value over the block, so changes don't click) and clips to
  [−1, 1].
- **Rules for `render`:**
  - **no allocations, locks or logging**;
  - the 32 voices and the sample bank are preallocated, and when every voice is busy the oldest is
    stolen (`stats().stolenVoices`);
  - samples are immutable once registered and live until the mixer is destroyed, so the audio
    thread never frees memory.
- **Voices:**
  - a sine tone with a 5 ms fade in and out;
  - a sample player (a mono sample plays on both sides; pan is constant‑power, with gain 1 at the
    centre).
- **One game thread** may call the game‑side API (single producer).

## Synthesizer (#47)
Every building block runs per sample with **no allocations**, so it can live on the audio thread.

| Block | Notes |
|-------|-------|
| `Oscillator` | Phase accumulator (`setFrequency(hz, rate)`, `next()` in [−1, 1]). Square and saw use **PolyBLEP** (less aliasing). Noise is "pitched" like sfxr: a new value 32 times per cycle; `NoiseLoop` is the NES short‑mode LFSR (periodic, metallic). `reset(seed)` makes noise deterministic |
| `Envelope` | Linear attack → decay → sustain until `noteOff()` → release. `sustain = 0` makes it percussive (it finishes by itself) |
| `Filter` | TPT state‑variable filter, 12 dB/oct; cutoff clamped to [10 Hz, 0.45 × rate], resonance 0..1 (Q 0.5–20). Stable at any setting |
| `Delay` | Stereo echo; `time`, `feedback` (≤ 0.95) and `mix`. The mixer has one, fed by each note's `delaySend`; `mixer.setDelay(settings)` |

**Notes:**
- `playNote(instrument, hz, velocity, duration, bus)` returns a `VoiceHandle`.
- `duration > 0`: the note releases by itself after that many seconds, then plays its release.
- `duration <= 0`: the note holds until `releaseNote(handle)`. `stopNote(handle)` cuts it at once.
- MIDI notes: `midiToHz(60)` = middle C.

**Voice stealing:** with all 32 voices busy, a new sound takes the quietest voice that is already
releasing, otherwise the oldest.

**Buses:**
- `AudioBus::Effects` (tones, notes and samples by default) and `AudioBus::Music`, each with
  `setBusVolume`.
- After the master gain, `softClip` keeps the output linear up to 0.8 and bends smoothly towards
  ±1 instead of hard clipping.

```cpp
mge::Instrument lead;
lead.wave = mge::Waveform::Square;
lead.envelope = {0.005f, 0.08f, 0.6f, 0.15f};
lead.filter = mge::FilterMode::LowPass;
lead.cutoff = 2500.0f;
lead.vibratoDepth = 0.15f;                 // semitones
audio->playNote(lead, mge::midiToHz(72), 0.8f, 0.3f);
```

## Sound effects, sfxr‑style (#48)
An effect is a **data struct** rendered once into a `Sample`, so playing it is as cheap as a WAV:

```cpp
const mge::SampleId jump = audio->addSfx(mge::sfx::jump());      // = addSample(renderSfx(params, rate))
audio->play(jump);
mge::SfxParams laser = mge::sfx::randomize(42);                  // or build one field by field
```

**`SfxParams`:**
- **Wave and duty:** waveform, duty and duty sweep.
- **Pitch:** base frequency, slide and delta slide (octaves/s and octaves/s²), a minimum frequency
  that ends the sound, vibrato, an arpeggio (multiplier after a time), and a repeat that restarts
  pitch and arpeggio.
- **Envelope:** attack, sustain with punch, decay.
- **Filters and phaser:** low‑pass (cutoff, sweep, resonance), high‑pass (cutoff, sweep), and a
  phaser (offset, sweep in ms).
- **Gain.**

**`renderSfx(params, rate, seed)`:**
- returns mono, `duration()` = attack + sustain + decay;
- deterministic per seed (noise);
- runs on the game thread, because it allocates.

**Presets** (code equivalents of `assets/sounds/*.wav`):

| Preset | Sound |
|--------|-------|
| `jump` | Square that rises ~7 octaves/s |
| `coin` | B5 then E6 (arpeggio), with punch |
| `hurt` | Saw falling fast, low‑passed |
| `explosion` | Low pitched noise, falling, a low‑pass sweeping down and a phaser |
| `powerUp` | Rising square that restarts every 0.11 s, with vibrato |
| `click` | A 40 ms blip, high‑passed |

**Variation:** `sfx::coin(seed)` with a seed other than 0 is a slight variation (`mutate(params, 0.1,
seed)`). `mutate(params, amount, seed)` and `randomize(seed)` make new effects with sensible ranges.

## Music sequencer (#49)
Music is C++ data: a `Song` has a tempo, instruments (the #47 `Instrument`), patterns and tracks.
Patterns are written like a tracker, one step per word:

| Token | Means |
|-------|-------|
| `C4`, `F#3`, `Bb2` | A note (MIDI: `C4` = 60, `A4` = 69) |
| `.` | Rest |
| `-` | Hold the previous note one more step |
| `x` | The pattern's default note (drums) |
| `|` | Ignored: a bar line, only for reading |

```cpp
mge::Song song(132.0f, 4);                                   // BPM, steps per beat
const int lead = song.addInstrument(leadInstrument);
const int verse = song.pattern("E5 . G5 . | C6 - B5 . | A5 . G5 . | E5 - - .");
const int hats = song.pattern(". . x . | . . x .", 1.0f, 96.0f);   // velocity, default note
song.addTrack(lead, {verse, verse});                        // patterns play back to back
song.setLoopStart(0);
const mge::SongId id = audio->addSong(song);                 // compiled once, then immutable
audio->playSong(id, 1.0f);                                   // loops forever; 1 s fade-in
```

**Tracks and loop:**
- A track plays its patterns in order.
- The song lasts as long as its longest track; shorter tracks stay silent until the loop.
- At the end, the song jumps to `loopStart` and continues.
- Each note holds for 92 % of its length, then plays its instrument's release.
- `Song::error()` explains why a song is invalid: a bad pattern text, a missing instrument or
  pattern, the tempo, or the loop start.

**Playback on the audio thread:**
- Timing is **sample‑accurate**: `render` splits its blocks exactly at note starts.
- Music notes go to `AudioBus::Music` (`setBusVolume`).
- **Crossfade:** `playSong(other, fadeSeconds)` fades the current song out while the new one fades in
  from its start. `stopMusic(fade)` fades everything out.
- `musicStep()` reports the current step, or −1 when nothing plays.
- Songs live in a fixed bank of 16, like samples: immutable once added, freed with the mixer.

**Example songs** (`mge::songs::`), used by the platformer, the sandbox and the gallery:
- `platformerTheme()`: 132 BPM chiptune, 64 steps. Pulse lead with vibrato and echo, triangle bass,
  noise hats, and a sine kick with a pitch drop.
- `sandboxAmbient()`: 64 BPM, ~15 s. Slow filtered triangle pads (C, Am, F, G) and sparse sine
  bells with echo.
- `sandboxNight()`: 52 BPM, ~18 s. Slower, calmer nocturnal pads (Am, F, C, Em) and gentle sine
  chimes with echo.

## Positional audio (#218)

`SpatialAudio` (`SpatialAudio.h`) turns `AudioSource` components into mixer voices heard by an `AudioListener` (usually on the
camera entity; −Z forward, +X right):

```cpp
AudioSource& steps = world.add<AudioSource>(enemy);
steps.sample = footstepsId;
steps.loop = true;
steps.attenuation = {AttenuationModel::Inverse, 2.0f, 40.0f, 1.0f};
// Each frame, after TransformSystem:
m_spatial.update(world.registry(), audio->mixer(), dt);
```

- Gain = `distanceGain` × rear gain (behind the listener) × occlusion gain; pan from the direction; behind and occluded
  sounds get a low-pass. `occlusion` can be a hook (e.g. a voxel raycast) or written by the game.
- At most `maxVoices` (24) sources play; the rest are virtual (ranked by priority, then loudness) and keep their time, so
  they resume at the right point. One-shots turn `playing` off when they end.
- Underneath: `Mixer::playSampleVoice` (handle; loop, start offset, priority, low-pass) and `setVoiceParams` (ramped over
  a block). A new voice never steals one with a higher priority (`MixerStats::droppedVoices`).
- Streaming: `AudioStream` wraps a `StreamDecoder` in a lock-free stereo ring buffer. A worker calls `pump()`; the audio
  thread only copies (`Mixer::addStream` + `playStream(id, fade)`, which shares the music players with songs, so they
  crossfade). `restart()` skips stale audio. Underruns are counted. `AudioModule::loadMusicStream` does all of this for OGG.
- Voice-over (#409): `Mixer::playVoiceStream(stream, gain, bus)` plays one non-owned stream on the Voice bus in its own
  slot (not a music player, not a stream id); another call replaces it. `voiceStreamInUse()` and
  `voiceStreamCommandsApplied()` tell the owner when a replaced stream can be freed (`AudioModule::playVoiceStream` does
  this). `voiceStreamLevel()` is the line's block RMS for lip sync; `busLevel(bus)` the RMS of any bus's mix;
  `analysis::amplitudeEnvelope` precomputes an envelope offline. `setDucking(DuckingSettings)` turns `target` (Music) down
  to `gain` while `source` (Voice) is above `threshold`, with attack/release time constants, ramped per block and on top
  of the bus volume (`duckingGain()`).
- Doppler pitch (#373): `dopplerPitch` gives the `(c + vl) / (c - vs)` shift along the source → listener axis, clamped to
  [0.5, 2.0]. `SpatialAudio` applies it to every voice from the velocities of the listener and sources (world position
  changes between updates; `AudioSource::velocity`); `settings.dopplerFactor` (0 = off) and `speedOfSound`. Voices take
  a playback rate: `SampleVoiceDesc::pitch` / `setVoiceParams(..., pitch)` (linear interpolation; pitch 1 stays exact).
- Reverb zones (#373): `ReverbZone` (sphere or axis-aligned box around the entity, `ReverbSettings` from `reverbs::room/
  hall/cave/outdoor`, `blendDistance`). Set `spatial.reverbBus = mixer.addBus("world", AudioBus::Effects)` and route
  sources to it: the zones around the listener are blended by weight and eased in (`reverbSmoothing` seconds) onto
  that bus's reverb; `outsideReverb` (dry by default) applies outside them.

## Bus graph (#373)

`Effects`, `Music`, `Voice` and `Ui` are built-in top-level buses. `mixer.addBus(name, parent)` adds more (up to
`Mixer::kMaxBuses` = 16), usable anywhere an `AudioBus` goes; `findBus(name)`. Each bus mixes its voices and child buses,
runs its insert effect, then applies its volume (`setBusVolume`, `setBusMuted`) and feeds its parent or the master.
Effects: `setBusEffect(bus, BusEffect{BusEffectType::Reverb | LowPass | Delay, ...})`; the DSP is allocated on the game
thread on first use, so the audio thread still never allocates or locks.

```cpp
const AudioBus world = mixer.addBus("world", AudioBus::Effects);
const AudioBus steps = mixer.addBus("footsteps", world);
mixer.setBusVolume(steps, 0.6f);                 // Footsteps × world × effects × master
mixer.setBusEffect(world, {BusEffectType::Reverb, mge::reverbs::hall()});
```

## Offline rendering and analysis (#50)
Audio can be produced and checked without a device:
- `renderOffline(mixer, frames | seconds)` runs `render` on the calling thread and returns the
  interleaved stereo buffer.
- `writeWav(path, samples, channels, rate)` writes 16‑bit PCM, with no dependencies (like
  `writePng`).

**`mge::analysis::`** measures mono signals (`channel(buffer, 2, 0)` extracts one):

| Function | Measures |
|----------|----------|
| `rms`, `peak` | Level |
| `zeroCrossingHz` | Pitch of a signal with one dominant tone |
| `toneAmplitude(hz)` | Amplitude of one frequency (Goertzel) |
| `spectralCentroid` | "Brightness": Hann‑windowed DFT over 2 048 samples |
| `onsets(threshold)` | Note starts (5 ms RMS windows crossing the threshold) |
| `lastAbove` | Where the sound ends |

**Golden values, not golden files:**
- Tests compare these *features*, with tolerances, so they hold across GCC/Clang and optimisation
  levels.
- Exact output is only checked for determinism: the same commands give byte‑identical buffers.

**`examples/audio_gallery`** (headless, always built, smoke test) writes
`<build>/gallery/audio/*.wav` plus a spectrogram `.png` of each. The spectrogram shows time on x,
0–8 kHz on y, and −60..0 dB as brightness. It covers:
- every waveform (an arpeggio);
- three ADSR shapes;
- a resonant filter sweep;
- echo + vibrato + a falling pitch slide;
- `sfx_*`: every preset and three random effects (#48);
- `song_platformer`, `song_sandbox_ambient`: one loop of each example song plus 2 s (#49).

## Speech to visemes (#542)
`analyseSpeech` is what `mge lipsync` runs; a game can do it too, on a worker, for voices that it gets while it runs (a minute of
voice takes a second or two at most). Every 10 ms it measures the level, the pitch, the hiss and the first two formants (linear
prediction), and finds the cheapest sequence of visemes for all of them, in which changing also costs. With the text, the sounds
keep the order of its letters and only their times are looked for. Without it, p, t and k can't be told from each other (all are
a silence): they become closed lips. The analysis is one of energy and resonances, without a model of a language: loud music or
several people at once confuse it.

## Tests
`tests/synth/test_mixer.cpp`:
- tone frequency (zero crossings), amplitude, duration and the fade‑in;
- pan, master volume ramp, mute;
- a sample plays once, exactly, across several blocks;
- `stopAll`; queue overflow and voice stealing;
- a game thread enqueuing while another thread renders (also under TSan).

`tests/synth/test_synth.cpp` (#47):
- every waveform's frequency, range and known RMS; pulse width; deterministic, centred noise; the
  8‑bit loop's period;
- ADSR timings; filter responses and stability at full resonance; echo timing and feedback;
- notes ending after duration + release; held notes, release and stop; bus volume;
- stealing a releasing voice first; the echo send; pitch slide; `softClip`.

`tests/synth/test_offline.cpp` (#50):
- `renderOffline` size and determinism;
- `writeWav` header and sample values, including clipping;
- per waveform: frequency, tone amplitude, centroid order sine < triangle < square < saw < noise;
  the sine's exact level; the square's 1/3 third harmonic and no even harmonics;
- the envelope over time and the note's end; a lower low‑pass cutoff gives a darker sound;
- onsets of four notes.

`tests/synth/test_sfx.cpp` (#48):
- every preset: its duration, determinism, range, and a quiet ending;
- jump rises, hurt falls, coin is B5 then E6;
- the explosion is noise whose centroid falls;
- power‑up rises, restarts and rises again;
- click is under 60 ms;
- seeded variations are slight and deterministic; 40 random effects are audible and finite.

`tests/synth/test_music.cpp` (#49):
- `noteFromName` and `parsePattern`, including hold, `x`, velocity and errors;
- `Song` length, event order and errors;
- notes start at their exact step (onsets), and the loop restarts at `loopStart`;
- `stopMusic`;
- a crossfade that lowers one song and raises the other with no jump in level;
- the Music bus;
- the example songs are valid, audible and below clipping.

`tests/synth/test_no_alloc.cpp` checks that `Mixer::render` allocates nothing with notes, samples, tones, the echo, voice
stealing, music (a song loop and a crossfade) and bus effects. It needs a build with `MGE_COUNT_ALLOCATIONS` (the `dev` and
`ci` presets) and is skipped elsewhere.

`tests/core/test_spsc_queue.cpp` covers the queue, including a 200 000‑item two‑thread stress test.

## Streams of their own (#532)
Music and voice-over have their players. Anything else that streams, such as the sound of a video, attaches its `AudioStream`:

```cpp
auto stream = std::make_shared<mge::AudioStream>(std::move(decoder), 24000, false);
stream->pump();                                       // And whenever stream->wantsData(), on any one thread
mixer.attachStream(stream, mge::AudioBus::Voice);     // Up to kMaxAttachedStreams; the mixer keeps it alive
stream->setGain(0.5f); stream->setPaused(true);       // Ramped
stream->playedFrames();                               // Its clock: what has been heard
stream->close();                                      // The mixer lets go of it
```
