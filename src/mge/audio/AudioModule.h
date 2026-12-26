#pragma once

#include <mge/core/Module.h>
#include <mge/synth/Mixer.h>
#include <mge/synth/Sfx.h>

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

struct SDL_AudioStream;

namespace mge {

    // Audio module (#46): connects a Mixer (mge_synth) to the default audio device using a
    // float32 stereo SDL_AudioStream. SDL invokes the mixer from its audio thread; the game talks to the
    // mixer through a lock-free queue. Without a device (or with SDL_AUDIODRIVER=dummy) the game continues
    // silently: this is not an error. MGE_MUTE=1 starts muted.
    //   auto* audio = getModule<mge::AudioModule>();
    //   audio->playTone({440.0f, 0.3f});                   // no files
    //   const SampleId jump = audio->loadWav("sounds/jump.wav");
    //   audio->play(jump);
    // Game thread: a single thread calls play/load/volume.
    class AudioModule : public Module {
    public:
        explicit AudioModule(int sampleRate = kDefaultSampleRate);
        ~AudioModule() override;

        const char* name() const override { return "Audio"; }
        bool onInit(Application& app) override;
        void onShutdown(Application& app) override;

        // Is a playback device active? (false: everything still works, just silently)
        bool hasDevice() const { return m_stream != nullptr; }
        Mixer& mixer() { return m_mixer; }

        // WAV → Sample at the mixer's sample rate (relative → mge::assetPath). kInvalidSample on failure
        SampleId loadWav(const std::filesystem::path& path);
        // Ogg Vorbis → Sample, decoded whole (for sound effects; music streaming is #218). Same rules as
        // loadWav
        SampleId loadOgg(const std::filesystem::path& path);
        // Picks loadWav or loadOgg from the extension (.wav / .ogg, any case)
        SampleId loadSound(const std::filesystem::path& path);
        SampleId addSample(Sample sample) { return m_mixer.addSample(std::move(sample)); }
        // Renders an sfxr effect (#48) at the mixer's sample rate and registers it: mge::sfx::jump(), coin()…
        SampleId addSfx(const SfxParams& params, std::uint64_t seed = 0) {
            return m_mixer.addSample(renderSfx(params, m_mixer.sampleRate(), seed));
        }

        bool play(SampleId sample, float gain = 1.0f, float pan = 0.0f) {
            return m_mixer.playSample(sample, gain, pan);
        }
        bool playTone(const ToneDesc& tone) { return m_mixer.playTone(tone); }
        // A note from a synthesized instrument (#47); see Mixer::playNote
        VoiceHandle playNote(const Instrument& instrument, float frequency, float velocity = 1.0f,
                             float duration = 0.25f, AudioBus bus = AudioBus::Effects) {
            return m_mixer.playNote(instrument, frequency, velocity, duration, bus);
        }
        bool releaseNote(VoiceHandle note) { return m_mixer.releaseNote(note); }
        bool stopNote(VoiceHandle note) { return m_mixer.stopNote(note); }
        bool setDelay(const DelaySettings& settings) { return m_mixer.setDelay(settings); }
        void setBusVolume(AudioBus bus, float volume) { m_mixer.setBusVolume(bus, volume); }
        // Music (#49): register a song (mge::Song) and play it in a loop; with fade, crossfades
        SongId addSong(const Song& song) { return m_mixer.addSong(song); }
        bool playSong(SongId song, float fadeSeconds = 0.0f) { return m_mixer.playSong(song, fadeSeconds); }
        bool stopMusic(float fadeSeconds = 0.0f) { return m_mixer.stopMusic(fadeSeconds); }
        // Streamed music (#218): the OGG stays compressed in memory and is decoded on a worker thread into a
        // ring buffer (about 1 s); never on the audio thread. Same path rules as loadOgg. kInvalidStream on
        // failure. playStream crossfades with songs and other streams like playSong.
        StreamId loadMusicStream(const std::filesystem::path& path, bool loop = true);
        bool playStream(StreamId stream, float fadeSeconds = 0.0f) {
            return m_mixer.playStream(stream, fadeSeconds);
        }
        // Next audio comes from the start of the stream (briefly silent while the worker refills)
        void restartStream(StreamId stream);
        const AudioStream* stream(StreamId stream) const;
        // Voice-over (#409): streams an OGG line on the Voice bus without touching music or the sample/stream
        // slots (thousands of #line:id files are fine). Another call replaces the current line at once;
        // replaced streams are freed once the audio thread lets go of them. Same path rules as loadOgg.
        bool playVoiceStream(const std::filesystem::path& path, float gain = 1.0f);
        bool stopVoiceStream();
        // The current line is still playing (false once it ended, was stopped or failed to load)
        bool voiceStreamPlaying() const;
        // How long the last line that was played is, for its subtitles (#535); 0 before the first one
        float voiceStreamSeconds() const { return m_voiceSeconds; }
        // Lip sync: RMS of the line's last audio block (0 when silent)
        float voiceLevel() const { return m_mixer.voiceStreamLevel(); }
        // Music ducking under voices (off by default), see Mixer::setDucking
        bool setDucking(const DuckingSettings& settings) { return m_mixer.setDucking(settings); }
        bool stopAll() { return m_mixer.stopAll(); }

        void setMasterVolume(float volume) { m_mixer.setMasterVolume(volume); }
        float masterVolume() const { return m_mixer.masterVolume(); }
        void setMuted(bool muted) { m_mixer.setMuted(muted); }
        bool muted() const { return m_mixer.muted(); }
        MixerStats stats() const { return m_mixer.stats(); }

    private:
        static void feed(void* userdata, SDL_AudioStream* stream, int additionalBytes, int totalBytes);

        void streamWorker();
        void stopStreamWorker();
        void startStreamWorker();   // Needs m_streamsMutex held
        void collectVoiceStreams(); // Needs m_streamsMutex held

        Mixer m_mixer;
        // Streams: owned here (the mixer keeps raw pointers); the worker pumps them every few milliseconds
        std::vector<std::unique_ptr<AudioStream>> m_streams;
        // Voice-over lines, newest last, each with the number of voice commands sent once it was played
        struct VoiceStreamSlot {
            std::unique_ptr<AudioStream> stream;
            std::uint64_t command = 0;
        };
        std::vector<VoiceStreamSlot> m_voiceStreams;
        std::uint64_t m_voiceCommandsSent = 0;
        float m_voiceSeconds = 0.0f;
        bool m_voicePlaying = false; // Game thread: a line was started and not stopped since
        mutable std::mutex m_streamsMutex;
        std::condition_variable m_streamsWake;
        std::thread m_streamThread;
        bool m_stopStreams = false; // Guarded by m_streamsMutex
        SDL_AudioStream* m_stream = nullptr;
        bool m_subsystem = false;
        std::vector<float> m_scratch; // Mixing block (preallocated in onInit, never on the audio thread)
    };
}
