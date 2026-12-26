#include <mge/audio/AudioModule.h>
#include <mge/audio/OggDecoder.h>

#include <mge/core/Assets.h>
#include <mge/core/Log.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <iterator>
#include <string>

namespace mge {

    namespace {
        constexpr std::size_t kBlockFrames = 1024; // Frames per Mixer::render call

        // Shuts down the audio subsystem; if it was the last SDL subsystem, quits SDL completely
        void quitAudioSubsystem() {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            if (SDL_WasInit(0) == 0) SDL_Quit();
        }
    }

    AudioModule::AudioModule(int sampleRate) : m_mixer(sampleRate) {}

    AudioModule::~AudioModule() {
        // In case the module is destroyed without onShutdown (failed init of another module)
        if (m_stream) SDL_DestroyAudioStream(m_stream);
        stopStreamWorker();
    }

    bool AudioModule::onInit(Application& /*app*/) {
        if (const char* mute = std::getenv("MGE_MUTE"); mute && std::string(mute) == "1")
            m_mixer.setMuted(true);
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            MGE_LOG_ERROR("Audio",
                          "Could not initialize SDL audio (continuing without sound): ", SDL_GetError());
            return true;
        }
        m_subsystem = true;

        m_scratch.assign(kBlockFrames * kAudioChannels, 0.0f);
        const SDL_AudioSpec spec{SDL_AUDIO_F32, kAudioChannels, m_mixer.sampleRate()};
        m_stream =
            SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &AudioModule::feed, this);
        if (!m_stream) {
            MGE_LOG_ERROR("Audio",
                          "Could not open audio device (continuing without sound): ", SDL_GetError());
            return true;
        }
        SDL_ResumeAudioStreamDevice(m_stream); // Device streams start paused
        MGE_LOG_INFO("Audio", "Audio: ", SDL_GetCurrentAudioDriver(), ", ", m_mixer.sampleRate(),
                     " Hz stereo float32", m_mixer.muted() ? " (muted: MGE_MUTE=1)" : "");
        return true;
    }

    void AudioModule::onShutdown(Application& /*app*/) {
        if (m_stream) {
            SDL_DestroyAudioStream(m_stream); // Closes the device; the callback stops running
            m_stream = nullptr;
        }
        stopStreamWorker();
        if (m_subsystem) {
            quitAudioSubsystem();
            m_subsystem = false;
            MGE_LOG_INFO("Audio", "Audio closed");
        }
    }

    // SDL audio thread: requests additionalBytes more. Mixed in blocks into m_scratch (preallocated)
    void AudioModule::feed(void* userdata, SDL_AudioStream* stream, int additionalBytes, int /*totalBytes*/) {
        auto* self = static_cast<AudioModule*>(userdata);
        constexpr int kFrameBytes = int(sizeof(float)) * kAudioChannels;
        std::size_t frames = std::size_t(std::max(additionalBytes, 0) / kFrameBytes);
        while (frames > 0) {
            const std::size_t block = std::min(frames, kBlockFrames);
            self->m_mixer.render(self->m_scratch.data(), block);
            SDL_PutAudioStreamData(stream, self->m_scratch.data(), int(block) * kFrameBytes);
            frames -= block;
        }
    }

    SampleId AudioModule::loadOgg(const std::filesystem::path& path) {
        const std::filesystem::path full = path.is_absolute() ? path : assetPath(path.generic_string());
        const std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
        if (!bytes) {
            MGE_LOG_ERROR("Audio", "Could not open ", full.string());
            return kInvalidSample;
        }
        std::optional<Sample> sample = decodeOgg(bytes->data(), bytes->size(), m_mixer.sampleRate());
        if (!sample) {
            MGE_LOG_ERROR("Audio", "Could not decode ", full.string());
            return kInvalidSample;
        }
        const SampleId id = m_mixer.addSample(std::move(*sample));
        if (id == kInvalidSample) MGE_LOG_ERROR("Audio", "Sample bank is full: ", full.string());
        return id;
    }

    StreamId AudioModule::loadMusicStream(const std::filesystem::path& path, bool loop) {
        const std::filesystem::path full = path.is_absolute() ? path : assetPath(path.generic_string());
        std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
        if (!bytes) {
            MGE_LOG_ERROR("Audio", "Could not open ", full.string());
            return kInvalidStream;
        }
        std::unique_ptr<VorbisStreamDecoder> decoder =
            VorbisStreamDecoder::open(std::move(*bytes), m_mixer.sampleRate());
        if (!decoder) {
            MGE_LOG_ERROR("Audio", "Could not decode ", full.string());
            return kInvalidStream;
        }
        auto stream =
            std::make_unique<AudioStream>(std::move(decoder), std::size_t(m_mixer.sampleRate()), loop);
        stream->pump(); // Ready to play at once
        std::lock_guard<std::mutex> lock(m_streamsMutex);
        const StreamId id = m_mixer.addStream(stream.get());
        if (id == kInvalidStream) {
            MGE_LOG_ERROR("Audio", "Too many music streams: ", full.string());
            return kInvalidStream;
        }
        m_streams.push_back(std::move(stream));
        startStreamWorker();
        return id;
    }

    void AudioModule::startStreamWorker() {
        if (!m_streamThread.joinable()) {
            m_stopStreams = false;
            m_streamThread = std::thread([this] { streamWorker(); });
        }
    }

    bool AudioModule::playVoiceStream(const std::filesystem::path& path, float gain) {
        const std::filesystem::path full = path.is_absolute() ? path : assetPath(path.generic_string());
        std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
        std::unique_ptr<VorbisStreamDecoder> decoder =
            bytes ? VorbisStreamDecoder::open(std::move(*bytes), m_mixer.sampleRate()) : nullptr;
        if (!decoder) {
            MGE_LOG_ERROR("Audio", "Could not ", bytes ? "decode " : "open ", full.string());
            stopVoiceStream();
            return false;
        }
        const float seconds = decoder->seconds();
        // Half a second of ring: lines start at once and stay small
        auto stream =
            std::make_unique<AudioStream>(std::move(decoder), std::size_t(m_mixer.sampleRate()) / 2, false);
        stream->pump();
        std::lock_guard<std::mutex> lock(m_streamsMutex);
        if (!m_mixer.playVoiceStream(stream.get(), gain)) {
            MGE_LOG_WARN("Audio", "Audio command queue full: voice line dropped (", full.string(), ")");
            return false;
        }
        m_voiceStreams.push_back({std::move(stream), ++m_voiceCommandsSent});
        m_voicePlaying = true;
        m_voiceSeconds = seconds;
        collectVoiceStreams();
        startStreamWorker();
        m_streamsWake.notify_one();
        return true;
    }

    bool AudioModule::stopVoiceStream() {
        m_voicePlaying = false;
        std::lock_guard<std::mutex> lock(m_streamsMutex);
        if (!m_mixer.stopVoiceStream()) return false;
        ++m_voiceCommandsSent;
        collectVoiceStreams();
        return true;
    }

    bool AudioModule::voiceStreamPlaying() const {
        std::lock_guard<std::mutex> lock(m_streamsMutex);
        if (!m_voicePlaying || m_voiceStreams.empty()) return false;
        return !m_voiceStreams.back().stream->finished();
    }

    void AudioModule::collectVoiceStreams() {
        // A stream may go once the audio thread has applied every command up to (and including) its own and
        // isn't reading it. Without a device nothing reads them: only the newest is kept.
        const std::uint64_t applied = m_stream ? m_mixer.voiceStreamCommandsApplied() : m_voiceCommandsSent;
        const AudioStream* inUse = m_stream ? m_mixer.voiceStreamInUse() : nullptr;
        for (std::size_t i = 0; i + 1 < m_voiceStreams.size();) {
            const VoiceStreamSlot& slot = m_voiceStreams[i];
            if (slot.command <= applied && slot.stream.get() != inUse)
                m_voiceStreams.erase(m_voiceStreams.begin() + std::ptrdiff_t(i));
            else
                ++i;
        }
    }

    void AudioModule::restartStream(StreamId id) {
        std::lock_guard<std::mutex> lock(m_streamsMutex);
        if (id < m_streams.size()) m_streams[id]->restart();
        m_streamsWake.notify_one();
    }

    const AudioStream* AudioModule::stream(StreamId id) const {
        return id < m_streams.size() ? m_streams[id].get() : nullptr;
    }

    // Worker: keeps every stream's ring buffer full (decoding happens here, never on the audio thread)
    void AudioModule::streamWorker() {
        std::unique_lock<std::mutex> lock(m_streamsMutex);
        while (!m_stopStreams) {
            for (auto& stream : m_streams) stream->pump();
            for (auto& slot : m_voiceStreams) slot.stream->pump();
            collectVoiceStreams();
            m_streamsWake.wait_for(lock, std::chrono::milliseconds(5), [this] { return m_stopStreams; });
        }
    }

    void AudioModule::stopStreamWorker() {
        {
            std::lock_guard<std::mutex> lock(m_streamsMutex);
            m_stopStreams = true;
        }
        m_streamsWake.notify_all();
        if (m_streamThread.joinable()) m_streamThread.join();
    }

    SampleId AudioModule::loadSound(const std::filesystem::path& path) {
        std::string ext = path.extension().string();
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (ext == ".ogg") return loadOgg(path);
        if (ext == ".wav") return loadWav(path);
        MGE_LOG_ERROR("Audio", "Unsupported sound format: ", path.string(), " (use .wav or .ogg)");
        return kInvalidSample;
    }

    SampleId AudioModule::loadWav(const std::filesystem::path& path) {
        const std::filesystem::path full = path.is_absolute() ? path : assetPath(path.generic_string());
        SDL_AudioSpec source{};
        Uint8* data = nullptr;
        Uint32 length = 0;
        const std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
        SDL_IOStream* io = bytes ? SDL_IOFromConstMem(bytes->data(), bytes->size()) : nullptr;
        if (!io || !SDL_LoadWAV_IO(io, true, &source, &data, &length)) {
            MGE_LOG_ERROR("Audio", "Could not load ", full.string(), ": ",
                          bytes ? SDL_GetError() : "not found");
            return kInvalidSample;
        }
        // Convert to float32 at the mixer's rate; mono stays mono (the mixer plays it on both channels)
        const int channels = std::min(source.channels, kAudioChannels);
        const SDL_AudioSpec target{SDL_AUDIO_F32, channels, m_mixer.sampleRate()};
        Uint8* converted = nullptr;
        int convertedLength = 0;
        const bool ok =
            SDL_ConvertAudioSamples(&source, data, int(length), &target, &converted, &convertedLength);
        SDL_free(data);
        if (!ok) {
            MGE_LOG_ERROR("Audio", "Could not convert ", full.string(), ": ", SDL_GetError());
            return kInvalidSample;
        }
        Sample sample;
        sample.channels = channels;
        sample.data.resize(std::size_t(convertedLength) / sizeof(float));
        std::memcpy(sample.data.data(), converted, sample.data.size() * sizeof(float));
        SDL_free(converted);
        const SampleId id = m_mixer.addSample(std::move(sample));
        if (id == kInvalidSample) MGE_LOG_ERROR("Audio", "Sample bank is full: ", full.string());
        return id;
    }
}
