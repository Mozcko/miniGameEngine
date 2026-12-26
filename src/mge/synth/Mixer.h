#pragma once

#include <mge/core/SpscQueue.h>
#include <mge/synth/AudioStream.h>
#include <mge/synth/Delay.h>
#include <mge/synth/Instrument.h>
#include <mge/synth/Music.h>
#include <mge/synth/Reverb.h>
#include <mge/synth/Sample.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace mge {

    // Simple sine tone (#46): minimal proof that sound works with no files
    struct ToneDesc {
        float frequency = 440.0f; // Hz
        float duration = 0.5f;    // Seconds
        float gain = 0.5f;        // 0..1
        float pan = 0.0f;         // -1 left .. 1 right
    };

    // Volume groups for the settings menu: effects (tones, notes, samples by default), music, voice
    // (dialogue) and UI sounds. The master volume applies on top.
    enum class AudioBus : std::uint8_t {
        Effects,
        Music,
        Voice,
        Ui
    };
    constexpr std::size_t kAudioBusCount = 4; // Built-in buses; Mixer::addBus adds more (#373)
    // "No bus": the parent of top-level buses (they feed the master), or a failed addBus / findBus
    constexpr AudioBus kNoBus = static_cast<AudioBus>(0xFF);

    // Insert effect of a bus (#373), applied to everything routed through it before its volume
    enum class BusEffectType : std::uint8_t {
        None,
        Reverb,  // ReverbSettings (dry/wet included)
        LowPass, // lowpassHz, 12 dB/octave
        Delay    // DelaySettings (echo added to the dry signal; up to Mixer::kMaxBusDelaySeconds)
    };
    struct BusEffect {
        BusEffectType type = BusEffectType::None;
        ReverbSettings reverb;
        float lowpassHz = 1000.0f;
        DelaySettings delay;
    };

    // Identifies a playing note so it can be released or stopped (0 = none)
    struct VoiceHandle {
        std::uint32_t id = 0;
        explicit operator bool() const { return id != 0; }
    };

    // A sample voice with a handle (#218): loops, starts part-way, has a priority and an optional low-pass,
    // and its gain/pan/low-pass can change while it plays (spatial audio)
    struct SampleVoiceDesc {
        float gain = 1.0f;
        float pan = 0.0f; // -1 left .. 1 right
        AudioBus bus = AudioBus::Effects;
        bool loop = false;
        std::size_t startFrame = 0; // Wrapped into the sample when looping
        int priority = 0;           // Voice stealing never takes a voice with a higher priority
        float lowpassHz = 0.0f;     // 0 = off
        float pitch = 1.0f;         // Playback rate (Doppler, #373): 2 = an octave up and twice as fast
    };

    using SongId = std::uint32_t;
    constexpr SongId kInvalidSong = 0xFFFFFFFFu;
    // Mixer::setDucking (#409)
    struct DuckingSettings {
        bool enabled = false;
        AudioBus source = AudioBus::Voice;
        AudioBus target = AudioBus::Music;
        float gain = 0.35f;          // Target bus multiplier while the source is active
        float threshold = 0.01f;     // Source RMS above which it counts as active
        float attackSeconds = 0.08f; // Time constant to duck (63 % of the way)
        float releaseSeconds = 0.6f; // Time constant to recover after the source goes quiet
    };

    using StreamId = std::uint32_t;
    constexpr StreamId kInvalidStream = 0xFFFFFFFFu;

    struct MixerStats {
        std::uint32_t activeVoices = 0;
        std::uint64_t droppedCommands = 0; // Command queue was full
        std::uint64_t stolenVoices = 0;    // No free voices: replaced an active one
        std::uint64_t droppedVoices = 0;   // No free voices and all outranked the new sample voice
    };

    // Engine mixer (#46, #47), headless: AudioModule connects it to the playback device; tests and the
    // gallery run it without a device.
    // - Game thread: play*/release/stop/addSample/volumes. Pushes commands into a lock-free queue
    //   (SpscQueue): only a single game thread may call them.
    // - Audio thread: render(). No memory allocations, no locks, no logging.
    // Registered samples are immutable and stay alive until the mixer is destroyed (the audio thread reads
    // them by id).
    class Mixer {
    public:
        static constexpr std::size_t kMaxVoices = 32;
        static constexpr std::size_t kMaxSamples = 256;
        static constexpr std::size_t kCommandCapacity = 256;
        static constexpr std::size_t kBlockFrames = 256; // render() processes chunks of this size
        static constexpr float kMaxDelaySeconds = 2.0f;
        static constexpr std::size_t kMaxSongs = 16;
        static constexpr std::size_t kMaxStreams = 16;
        static constexpr std::size_t kMaxBuses = 16; // Built-in ones included
        static constexpr float kMaxBusDelaySeconds = 1.0f;

        explicit Mixer(int sampleRate = kDefaultSampleRate);
        ~Mixer();
        Mixer(const Mixer&) = delete;
        Mixer& operator=(const Mixer&) = delete;

        int sampleRate() const { return m_sampleRate; }

        // --- Game thread ---
        // Registers a sound (already at sampleRate()). Returns kInvalidSample if empty or bank is full
        SampleId addSample(Sample sample);
        const Sample* sample(SampleId id) const;
        std::size_t sampleCount() const { return m_sampleCount.load(std::memory_order_acquire); }

        // false / empty handle = command queue was full (counted in stats().droppedCommands)
        bool playTone(const ToneDesc& tone);
        bool playSample(SampleId id, float gain = 1.0f, float pan = 0.0f, AudioBus bus = AudioBus::Effects);
        // Plays a note on the instrument at frequency Hz (midiToHz for MIDI notes). duration: seconds until
        // release (then the release stage plays); <= 0 = held until releaseNote
        VoiceHandle playNote(const Instrument& instrument, float frequency, float velocity = 1.0f,
                             float duration = 0.25f, AudioBus bus = AudioBus::Effects);
        // Sample voice with a handle (stop it with stopNote). Empty handle: unknown sample or full queue.
        // When every voice is busy, it steals the lowest-priority (then oldest) voice whose priority is not
        // higher than its own, or is dropped.
        VoiceHandle playSampleVoice(SampleId id, const SampleVoiceDesc& desc);
        // Changes a playing sample voice; the gain change is ramped over one block (no clicks)
        bool setVoiceParams(VoiceHandle voice, float gain, float pan, float lowpassHz = 0.0f,
                            float pitch = 1.0f);
        bool releaseNote(VoiceHandle note); // Enters release (fades out via its envelope)
        bool stopNote(VoiceHandle note);    // Cuts off immediately (notes and sample voices)
        bool stopAll();                     // Voices and music
        bool setDelay(const DelaySettings& settings);

        // Music (#49): register a song (compiled here; invalid → kInvalidSong) and play it in a loop on the
        // Music bus. Switching songs with fadeSeconds > 0 performs a crossfade
        SongId addSong(const Song& song);
        bool playSong(SongId song, float fadeSeconds = 0.0f);
        bool stopMusic(float fadeSeconds = 0.0f);
        // Streamed music (#218): register an AudioStream (not owned: it must outlive its playback; something
        // must call its pump() on a worker) and play it on the Music bus. Shares the two music players with
        // songs, so playStream/playSong crossfade with each other. A non-looping stream stops at its end.
        StreamId addStream(AudioStream* stream);
        bool playStream(StreamId stream, float fadeSeconds = 0.0f);
        // Voice-over (#409): one replaceable stream on the Voice bus (or `bus`), independent of the music
        // players and of the sample/stream slots. Playing another replaces the current one at once. The
        // stream is not owned: keep it alive (and pumped) until voiceStreamInUse() no longer returns it.
        bool playVoiceStream(AudioStream* stream, float gain = 1.0f, AudioBus bus = AudioBus::Voice);
        bool stopVoiceStream();
        // The stream the audio thread is reading (nullptr when none): an older one may be destroyed once this
        // has moved past it
        const AudioStream* voiceStreamInUse() const {
            return m_voiceStreamInUse.load(std::memory_order_acquire);
        }
        // playVoiceStream / stopVoiceStream calls the audio thread has applied so far (with voiceStreamInUse,
        // tells the owner when a replaced stream is no longer read)
        std::uint64_t voiceStreamCommandsApplied() const {
            return m_voiceCommandsApplied.load(std::memory_order_acquire);
        }
        // Streams of their own (#532: the sound of a video), up to kMaxAttachedStreams at once, on top of the
        // music and the voice-over. The mixer shares them until stream->close(). Their volume and pause are
        // in the stream. false: no room, or an unknown bus
        static constexpr std::size_t kMaxAttachedStreams = 8;
        bool attachStream(std::shared_ptr<AudioStream> stream, AudioBus bus = AudioBus::Effects);
        std::size_t attachedStreams(); // That haven't been let go
        // RMS of the voice-over stream's last block (mono, after its gain), for lip sync (jaw bones, morph
        // weights)
        float voiceStreamLevel() const { return m_voiceStreamLevel.load(std::memory_order_relaxed); }
        // RMS of a bus's mix (its voices, streams and child buses, before its effect and volume) in the last
        // block
        float busLevel(AudioBus bus) const;
        // Ducking: while `source` is louder than `threshold` (RMS), `target` is turned down to `gain`,
        // ramping over attack/release. On top of setBusVolume (the user's volume is never changed). Off by
        // default.
        bool setDucking(const DuckingSettings& settings);
        // Current ducking multiplier on the target bus (1 = not ducked)
        float duckingGain() const { return m_duckGainOut.load(std::memory_order_relaxed); }

        // Current step of the playing song (-1 = none, or a stream). For tests and tools
        int musicStep() const { return m_musicStep.load(std::memory_order_relaxed); }

        // Master and per-bus volume 0..1 (master is smoothed to avoid clicks) and mute
        void setMasterVolume(float volume);
        float masterVolume() const { return m_masterVolume.load(std::memory_order_relaxed); }
        void setBusVolume(AudioBus bus, float volume);
        float busVolume(AudioBus bus) const;
        void setMuted(bool muted) { m_muted.store(muted, std::memory_order_relaxed); }
        bool muted() const { return m_muted.load(std::memory_order_relaxed); }

        // Bus graph (#373). The four AudioBus values are built-in top-level buses ("effects", "music",
        // "voice", "ui"). addBus adds one routed into `parent` (kNoBus = straight to the master) and returns
        // its id, to use wherever an AudioBus goes (voices, sources, volumes); kNoBus when full, the parent
        // is unknown or the name is taken. Every bus mixes its voices and child buses, applies its effect,
        // then its volume.
        AudioBus addBus(std::string_view name, AudioBus parent = kNoBus);
        AudioBus findBus(std::string_view name) const; // kNoBus if unknown
        std::size_t busCount() const { return m_busCount.load(std::memory_order_acquire); }
        AudioBus busParent(AudioBus bus) const;
        void setBusMuted(AudioBus bus, bool muted);
        bool busMuted(AudioBus bus) const;
        // Sets the bus's insert effect. Its DSP state is allocated here, on the game thread, the first time;
        // false: unknown bus or full command queue
        bool setBusEffect(AudioBus bus, const BusEffect& effect);

        MixerStats stats() const;

        // --- Audio thread ---
        // Writes frames × 2 floats (interleaved stereo) into out
        void render(float* out, std::size_t frames);

    private:
        enum class CommandType : std::uint8_t {
            PlayTone,
            PlaySample,
            PlayNote,
            Release,
            Stop,
            StopAll,
            SetDelay,
            PlaySong,
            StopMusic,
            SetVoice,
            PlayStream,
            SetBusEffect,
            PlayVoiceStream,
            StopVoiceStream,
            SetDucking
        };
        struct Command {
            CommandType type = CommandType::StopAll;
            AudioBus bus = AudioBus::Effects;
            ToneDesc tone;
            Instrument instrument;
            DelaySettings delay;
            SampleId sample = kInvalidSample; // Or the song (PlaySong)
            std::uint32_t noteId = 0;
            float frequency = 0.0f;
            float gain = 1.0f; // Sample gain or note velocity
            float pan = 0.0f;
            float duration = 0.0f; // Or fade duration (PlaySong/StopMusic)
            // Sample voices
            bool loop = false;
            std::size_t startFrame = 0;
            int priority = 0;
            float lowpassHz = 0.0f;
            float pitch = 1.0f;
            BusEffect effect;              // SetBusEffect
            AudioStream* stream = nullptr; // PlayVoiceStream
            DuckingSettings ducking;       // SetDucking
        };

        // Song ready for the audio thread: notes sorted in time order
        struct CompiledSong {
            std::vector<Song::Event> events;
            std::vector<Instrument> instruments;
            int lengthSteps = 0;
            int loopStart = 0;
            double framesPerStep = 0.0;
        };
        // Plays one song; two instances allow crossfading
        struct MusicPlayer {
            const CompiledSong* song = nullptr;
            AudioStream* stream = nullptr; // Instead of a song
            double position = 0.0;         // Frames since step 0
            std::size_t next = 0;          // Next note index
            float gain = 0.0f;
            float target = 0.0f;
            float fadePerFrame = 0.0f;
            bool active = false;
        };

        enum class VoiceKind : std::uint8_t {
            Free,
            Tone,
            Sample,
            Note
        };
        struct Voice {
            VoiceKind kind = VoiceKind::Free;
            AudioBus bus = AudioBus::Effects;
            std::uint64_t startOrder = 0; // For stealing the oldest voice
            std::uint32_t noteId = 0;
            int player = -1; // Music note: which player triggered it (for its fade gain)
            float gainLeft = 0.0f;
            float gainRight = 0.0f;
            float targetLeft = 0.0f; // Sample voices: gains ramp toward these over a block
            float targetRight = 0.0f;
            int priority = 0;
            bool loop = false;
            float lowpass = 0.0f; // Coefficient of two cascaded one-pole stages, 12 dB/octave (0 = off)
            float lowLeft = 0.0f;
            float lowRight = 0.0f;
            float lowLeft2 = 0.0f;
            float lowRight2 = 0.0f;
            std::size_t frame = 0;
            std::size_t totalFrames = 0; // Tone/sample: length; note: frames until release (0 = held)
            // Tone
            double phase = 0.0;
            double phaseStep = 0.0;
            std::size_t fadeFrames = 0;
            // Sample
            const Sample* sample = nullptr;
            float pitch = 1.0f;    // Playback rate; 1 = frame by frame (exact samples)
            double position = 0.0; // Fractional frame when pitch != 1
            // Note
            Oscillator oscillator;
            Envelope envelope;
            Filter filter;
            float baseFrequency = 0.0f;
            float vibratoDepth = 0.0f;
            float vibratoRate = 0.0f;
            float pitchSlide = 0.0f;
            float delaySend = 0.0f;
        };

        bool enqueue(const Command& command);
        void applyCommands();
        Voice* allocateVoice(int priority = 0); // nullptr: every voice has a higher priority
        float lowpassCoefficient(float hz) const;
        void startVoice(const Instrument& instrument, float frequency, float velocity, float duration,
                        AudioBus bus, std::uint32_t noteId, int player);
        // Music: frames until the next note (or loop), trigger due notes, advance and fade
        std::size_t framesUntilMusicEvent() const;
        void triggerMusic();
        void advanceMusic(std::size_t frames);
        void stopPlayer(MusicPlayer& player, float fadeSeconds);
        MusicPlayer& startPlayer(float fadeSeconds); // Fades out the current one, returns the other
        // Accumulates the voice into out (frames ≤ kBlockFrames) scaled by gain, and its echo send into
        // m_send scaled by sendGain (the bus chain's volume)
        void mixVoice(Voice& voice, float* out, std::size_t frames, float gain, float sendGain);
        // Applies a bus's insert effect in place (audio thread)
        void processBusEffect(std::size_t bus, float* buffer, std::size_t frames);
        std::size_t busIndex(AudioBus bus) const; // Voices on an unknown bus play on Effects
        void renderBlock(float* out, std::size_t frames);

        int m_sampleRate;
        SpscQueue<Command, kCommandCapacity> m_commands;
        std::atomic<std::uint64_t> m_dropped{0};
        std::uint32_t m_nextNoteId = 1; // Game thread

        // Sample bank: fixed size, written on the game thread before publishing the id
        std::unique_ptr<Sample[]> m_samples;
        std::atomic<std::size_t> m_sampleCount{0};
        std::unique_ptr<CompiledSong[]> m_songs; // Same as samples: fixed size, id published last
        std::atomic<std::size_t> m_songCount{0};
        std::array<AudioStream*, kMaxStreams> m_streams{};
        std::atomic<std::size_t> m_streamCount{0};
        std::array<float, kBlockFrames * 2> m_streamBuffer{};

        // Audio thread state
        std::unique_ptr<std::array<Voice, kMaxVoices>> m_voices;
        std::uint64_t m_nextOrder = 0;
        float m_currentGain = 1.0f; // Applied gain (ramps smoothly toward target)
        Delay m_delay;
        std::array<float, kBlockFrames * 2> m_send{}; // Echo send buffer for the current block
        std::array<MusicPlayer, 2> m_players{};
        std::atomic<int> m_musicStep{-1};
        std::atomic<std::uint32_t> m_activeVoices{0};
        std::atomic<std::uint64_t> m_stolen{0};
        std::atomic<std::uint64_t> m_droppedVoices{0};

        std::atomic<float> m_masterVolume{1.0f};
        std::array<std::atomic<float>, kMaxBuses> m_busVolume{};
        std::atomic<bool> m_muted{false};

        // Bus graph: names and parents are written on the game thread before m_busCount publishes the bus
        std::array<std::string, kMaxBuses> m_busNames;
        std::array<std::uint8_t, kMaxBuses> m_busParent{};
        std::atomic<std::size_t> m_busCount{kAudioBusCount};
        std::array<std::atomic<bool>, kMaxBuses> m_busMuted{};
        // Effect DSP, allocated on the game thread and published before the command that uses it
        std::array<std::unique_ptr<Reverb>, kMaxBuses> m_busReverb;
        std::array<std::unique_ptr<Delay>, kMaxBuses> m_busDelay;
        struct BusState { // Audio thread
            BusEffectType effect = BusEffectType::None;
            float lowpass = 0.0f; // Coefficient
            float lowLeft = 0.0f, lowRight = 0.0f, lowLeft2 = 0.0f, lowRight2 = 0.0f;
        };
        std::array<BusState, kMaxBuses> m_busState{};
        std::unique_ptr<std::array<std::array<float, kBlockFrames * 2>, kMaxBuses>> m_busBuffers;

        // Attached streams (#532). The game thread fills a free slot and offers it; the audio thread takes
        // it, and frees it once the stream is closed. The game thread drops the stream, so nothing is
        // destroyed on the audio thread
        enum class SlotState : std::uint8_t {
            Free,
            Offered,
            Taken
        };
        struct AttachedStream {
            std::atomic<SlotState> state{SlotState::Free};
            std::shared_ptr<AudioStream> stream; // Game thread; the audio thread only between Taken and Free
            AudioBus bus = AudioBus::Effects;
        };
        void collectAttachedStreams();
        std::array<AttachedStream, kMaxAttachedStreams> m_attached{};

        // Voice-over stream and ducking (#409): audio thread state, published through atomics
        AudioStream* m_voiceStream = nullptr;
        float m_voiceStreamGain = 1.0f;
        AudioBus m_voiceStreamBus = AudioBus::Voice;
        std::atomic<const AudioStream*> m_voiceStreamInUse{nullptr};
        std::atomic<std::uint64_t> m_voiceCommandsApplied{0};
        std::atomic<float> m_voiceStreamLevel{0.0f};
        std::array<std::atomic<float>, kMaxBuses> m_busLevel{};
        DuckingSettings m_ducking;
        float m_duckGain = 1.0f;
        std::atomic<float> m_duckGainOut{1.0f};
    };

    // Constant-power left/right gains for pan in [-1, 1]
    void panGains(float pan, float& left, float& right);
    // Soft clipping: linear up to 0.8, then curves smoothly toward ±1 instead of hard clipping
    float softClip(float x);
}
