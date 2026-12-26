#include <mge/video/VideoPlayer.h>

#include <mge/core/Assets.h>
#include <mge/core/Inspect.h>
#include <mge/core/Jobs.h>
#include <mge/core/Log.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <mutex>
#include <optional>
#include <utility>

namespace mge {

    namespace {
        // Of sound, decoded in advance
        constexpr double kSoundAheadSeconds = 0.5;
        // How far the clock may be from the sound before it jumps to it instead of approaching it
        constexpr double kMaxDrift = 0.15;
        constexpr double kDriftPerSecond = 4.0;
        // Pictures that are late aren't converted, except one of these
        constexpr int kMaxSkipped = 4;
        std::atomic<std::uint64_t> nextRevision{1};
    } // namespace

    // One thread at a time decodes (`decoding`): the job that is queued or running, or update(). The rest is
    // under the mutex. It is alive for as long as either the player or a job needs it.
    struct VideoPlayer::State {
        std::unique_ptr<VideoDecoder> pictures;
        std::shared_ptr<AudioStream> sound;
        VideoAudioDecoder* soundDecoder = nullptr; // Of `sound`
        std::size_t framesAhead = 4;
        int skipped = 0;
        std::atomic<double> clock{0.0}; // Pictures from before this are late

        std::mutex mutex;
        std::deque<Picture> ready;
        std::vector<Picture> spare; // Their memory is used again
        std::optional<double> jumpTo;
        bool decoding = false;
        bool atEnd = false; // There are no more pictures
        bool closed = false;

        bool soundNeeded() const { return sound && sound->wantsData(); }
        // With the mutex
        bool picturesNeeded() const { return jumpTo || (!atEnd && ready.size() < framesAhead); }

        // Decodes one picture and some sound. false: there is nothing to do for now, and it stops `decoding`
        bool step();
        void clearReady() {
            for (Picture& picture : ready) spare.push_back(std::move(picture));
            ready.clear();
        }
    };

    bool VideoPlayer::State::step() {
        std::optional<double> jump;
        Picture picture;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (closed || (!picturesNeeded() && !soundNeeded())) {
                decoding = false;
                return false;
            }
            jump = std::exchange(jumpTo, std::nullopt);
            if (jump) {
                clearReady();
                atEnd = false;
            }
            if (!spare.empty()) {
                picture = std::move(spare.back());
                spare.pop_back();
            }
        }
        if (sound) sound->pump();

        bool found = false;
        bool wanted = true;
        if (jump) {
            found = pictures->seek(*jump);
            skipped = 0;
        } else {
            {
                std::lock_guard<std::mutex> lock(mutex);
                wanted = picturesNeeded(); // It may have been only for the sound
            }
            if (wanted) found = pictures->next();
        }
        bool late = false;
        if (found) {
            late =
                !jump && skipped < kMaxSkipped &&
                pictures->time() + 1.0 / pictures->info().frameRate < clock.load(std::memory_order_relaxed);
            skipped = late ? skipped + 1 : 0;
            picture.time = pictures->time();
            if (!late) {
                picture.rgba.resize(std::size_t(pictures->info().width) *
                                    std::size_t(pictures->info().height) * 4);
                pictures->pixels(picture.rgba.data());
            }
        }

        std::lock_guard<std::mutex> lock(mutex);
        if (found && !late && !jumpTo) {
            ready.push_back(std::move(picture));
        } else {
            spare.push_back(std::move(picture));
        }
        if (wanted && !found && !jumpTo) atEnd = true;
        return true;
    }

    VideoPlayer::VideoPlayer() = default;
    VideoPlayer::~VideoPlayer() {
        close();
    }
    VideoPlayer::VideoPlayer(VideoPlayer&&) noexcept = default;
    VideoPlayer& VideoPlayer::operator=(VideoPlayer&& other) noexcept {
        if (this != &other) {
            close();
            m_state = std::move(other.m_state);
            m_jobs = other.m_jobs;
            m_info = other.m_info;
            m_shown = std::move(other.m_shown);
            m_revision = other.m_revision;
            m_time = other.m_time;
            m_soundStart = other.m_soundStart;
            m_soundRate = other.m_soundRate;
            m_volume = other.m_volume;
            m_playing = other.m_playing;
            m_loop = other.m_loop;
            m_ended = other.m_ended;
            m_showNext = other.m_showNext;
            m_deterministic = other.m_deterministic;
        }
        return *this;
    }

    bool VideoPlayer::open(const std::filesystem::path& path, const VideoSettings& settings) {
        close();
        std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
        if (!bytes) {
            MGE_LOG_ERROR("Video", "Could not open ", path.generic_string());
            return false;
        }
        if (start(std::move(*bytes), settings)) return true;
        MGE_LOG_ERROR("Video", "Could not play ", path.generic_string());
        return false;
    }

    bool VideoPlayer::open(std::vector<std::uint8_t> bytes, const VideoSettings& settings) {
        close();
        return start(std::move(bytes), settings);
    }

    bool VideoPlayer::start(std::vector<std::uint8_t> bytes, const VideoSettings& settings) {
        const VideoBytes shared = std::make_shared<const std::vector<std::uint8_t>>(std::move(bytes));
        std::unique_ptr<VideoDecoder> pictures = VideoDecoder::open(shared);
        if (!pictures) return false;
        m_info = pictures->info();
        auto state = std::make_shared<State>();
        state->pictures = std::move(pictures);
        state->framesAhead = std::max<std::size_t>(settings.framesAhead, 1);

        m_deterministic = envFlag("MGE_DETERMINISTIC");
        m_jobs = m_deterministic ? nullptr : settings.jobs;
        m_volume = settings.volume;
        m_loop = settings.loop;
        m_playing = settings.playing;
        m_ended = false;
        m_showNext = true;
        m_time = 0.0;
        m_soundStart = 0.0;

        // The header may say that there is sound where there is none, and the other way round
        m_info.hasAudio = false;
        m_soundRate = settings.mixer ? settings.mixer->sampleRate() : kDefaultSampleRate;
        if (std::unique_ptr<VideoAudioDecoder> decoder = VideoAudioDecoder::open(shared, m_soundRate)) {
            m_info.hasAudio = true;
            if (settings.mixer) {
                state->soundDecoder = decoder.get();
                state->sound = std::make_shared<AudioStream>(
                    std::move(decoder), std::size_t(kSoundAheadSeconds * double(m_soundRate)), false);
                state->sound->setGain(m_volume);
                state->sound->setPaused(!m_playing);
                state->sound->pump(); // Ready to play at once
                if (!settings.mixer->attachStream(state->sound, settings.bus)) {
                    MGE_LOG_WARN("Video", "Too many videos with sound: this one plays without");
                    state->sound.reset();
                    state->soundDecoder = nullptr;
                }
            }
        }
        m_state = std::move(state);
        if (m_jobs) decodeInBackground();
        return true;
    }

    void VideoPlayer::close() {
        if (!m_state) return;
        if (m_state->sound) m_state->sound->close();
        {
            std::lock_guard<std::mutex> lock(m_state->mutex);
            m_state->closed = true;
        }
        m_state.reset();
        m_shown = {};
        m_info = {};
        m_time = 0.0;
        m_revision = 0;
    }

    void VideoPlayer::play() {
        if (!m_state) return;
        if (m_ended) jump(0.0);
        m_playing = true;
        if (m_state->sound) m_state->sound->setPaused(false);
    }

    void VideoPlayer::pause() {
        if (!m_state) return;
        m_playing = false;
        if (m_state->sound) m_state->sound->setPaused(true);
    }

    void VideoPlayer::setVolume(float volume) {
        m_volume = std::max(volume, 0.0f);
        if (m_state && m_state->sound) m_state->sound->setGain(m_volume);
    }

    void VideoPlayer::seek(double seconds) {
        if (m_state) jump(std::isfinite(seconds) ? std::clamp(seconds, 0.0, m_info.seconds) : 0.0);
    }

    void VideoPlayer::jump(double seconds) {
        State& state = *m_state;
        m_time = seconds;
        m_ended = false;
        m_showNext = true;
        state.clock.store(seconds, std::memory_order_relaxed);
        if (state.sound) {
            m_soundStart = seconds;
            state.soundDecoder->setStart(seconds);
            state.sound->restart();
        }
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            state.jumpTo = seconds;
            state.clearReady();
        }
        if (m_jobs) decodeInBackground();
    }

    void VideoPlayer::decodeInBackground() {
        {
            std::lock_guard<std::mutex> lock(m_state->mutex);
            if (m_state->decoding || (!m_state->picturesNeeded() && !m_state->soundNeeded())) return;
            m_state->decoding = true;
        }
        // One picture per job, so that others get their turn
        struct Decode {
            std::shared_ptr<State> state;
            JobSystem* jobs;
            void operator()() const {
                if (state->step()) jobs->run(*this);
            }
        };
        m_jobs->run(Decode{m_state, m_jobs});
    }

    void VideoPlayer::advanceClock(float dt) {
        m_time += double(std::max(dt, 0.0f));
        const AudioStream* sound = m_state->sound.get();
        if (!sound || m_deterministic || sound->finished()) return;
        const std::uint64_t played = sound->playedFrames();
        if (played == 0) return; // It hasn't started, or nobody plays it
        const double heard = m_soundStart + double(played) / double(m_soundRate);
        const double drift = heard - m_time;
        if (std::abs(drift) > kMaxDrift)
            m_time = heard;
        else
            m_time += drift * std::min(double(dt) * kDriftPerSecond, 1.0); // It advances in blocks: smoothly
    }

    bool VideoPlayer::takePicture() {
        State& state = *m_state;
        std::lock_guard<std::mutex> lock(state.mutex);
        if (state.jumpTo) return false; // These are from before
        bool isNew = false;
        while (!state.ready.empty() && (m_showNext || state.ready.front().time <= m_time + 1e-6)) {
            state.spare.push_back(std::move(m_shown));
            m_shown = std::move(state.ready.front());
            state.ready.pop_front();
            m_showNext = false;
            isNew = true;
        }
        if (isNew) m_revision = nextRevision.fetch_add(1, std::memory_order_relaxed);
        return isNew;
    }

    bool VideoPlayer::update(float dt) {
        if (!m_state) return false;
        State& state = *m_state;
        if (m_playing && !m_ended) advanceClock(dt);
        if (m_time >= m_info.seconds && !m_ended) {
            if (m_loop && m_playing) {
                jump(0.0);
            } else {
                m_time = m_info.seconds;
                m_ended = m_playing;
            }
        }
        state.clock.store(m_time, std::memory_order_relaxed);

        if (m_jobs) {
            const bool isNew = takePicture();
            decodeInBackground();
            return isNew;
        }
        bool isNew = false;
        for (;;) {
            isNew |= takePicture();
            {
                // Up to the picture after this time
                std::lock_guard<std::mutex> lock(state.mutex);
                if (!state.jumpTo && (state.atEnd || !state.ready.empty()) && !state.soundNeeded()) break;
                state.decoding = true;
            }
            if (!state.step()) break;
        }
        return isNew;
    }

} // namespace mge
