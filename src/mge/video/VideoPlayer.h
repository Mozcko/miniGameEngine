#pragma once

#include <mge/synth/Mixer.h>
#include <mge/video/VideoDecoder.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace mge {

    class JobSystem;

    struct VideoSettings {
        // Decodes on its workers; nullptr: in update()
        JobSystem* jobs = nullptr;
        // Plays the sound; nullptr: a video without sound
        Mixer* mixer = nullptr;
        // Of its volume. In Voice, DuckingSettings turn the music of the game down while the video plays
        AudioBus bus = AudioBus::Voice;
        float volume = 1.0f;
        bool loop = false;
        bool playing = true; // false: stays at the first frame until play()
        // Decoded in advance, for scenes that are slow to decode. Each is width x height x 4 bytes
        std::size_t framesAhead = 4;
    };

    // Plays a video file (#532): the pictures for the game to draw, and the sound through its mixer. The
    // sound sets the pace, and the pictures follow it: they never drift apart, and slow frames of the game
    // skip some. Without sound, or without an audio device, time is that of update(). For MPEG-1 files, see
    // VideoDecoder.h.
    //
    //     mge::VideoPlayer video;                                               // With mge_graphics:
    //     mge::VideoTexture screen;
    //     video.open("videos/intro.mpg", {&jobs(), &audio->mixer()});
    //     video.update(dt);                                                     // Each frame
    //     screen.update(device, video);
    //     ui.image(screen.texture().gpu(), …);
    //     if (video.ended() || skip) video.close();
    //
    // Under MGE_DETERMINISTIC=1 each frame of the game shows the same picture in every run. One thread uses
    // it.
    class VideoPlayer {
    public:
        VideoPlayer();
        ~VideoPlayer(); // Doesn't wait for the workers
        VideoPlayer(VideoPlayer&&) noexcept;
        VideoPlayer& operator=(VideoPlayer&&) noexcept;

        // Relative paths are to the asset root, also in packs. Closes the one before. false (and a log) if it
        // can't be played; ended() is then true, so that a game that waits for the end goes on.
        bool open(const std::filesystem::path& path, const VideoSettings& settings = {});
        bool open(std::vector<std::uint8_t> bytes, const VideoSettings& settings = {});
        void close();
        bool isOpen() const { return m_state != nullptr; }

        void play(); // From the start, if it had ended
        void pause();
        bool playing() const { return isOpen() && m_playing && !m_ended; }
        // The frame at this second is shown as soon as it is decoded, also while paused
        void seek(double seconds);
        void setLoop(bool loop) { m_loop = loop; }
        bool loop() const { return m_loop; }
        void setVolume(float volume);
        float volume() const { return m_volume; }

        // Each frame of the game. true: there is a new picture
        bool update(float dt);

        // The one to show now: RGBA8, row 0 at the top, info().width x info().height x 4 bytes. Empty until
        // the first one is decoded, a few milliseconds after open()
        const std::vector<std::uint8_t>& pixels() const { return m_shown.rgba; }
        double shownTime() const { return m_shown.time; } // When it starts, in the video
        // Goes up with each picture; never the same in two videos
        std::uint64_t revision() const { return m_revision; }

        const VideoInfo& info() const { return m_info; }
        double time() const { return m_time; } // Seconds; for ui::Subtitles::follow()
        double seconds() const { return m_info.seconds; }
        bool ended() const { return !isOpen() || m_ended; }

    private:
        struct Picture {
            std::vector<std::uint8_t> rgba;
            double time = 0.0;
        };
        struct State; // Shared with the job that decodes

        bool start(std::vector<std::uint8_t> bytes, const VideoSettings& settings);
        void decodeInBackground();
        bool takePicture();
        void advanceClock(float dt);
        void jump(double seconds);

        std::shared_ptr<State> m_state;
        JobSystem* m_jobs = nullptr;
        VideoInfo m_info;
        Picture m_shown;
        std::uint64_t m_revision = 0;
        double m_time = 0.0;
        double m_soundStart = 0.0; // Second of the video where the stream (re)started
        int m_soundRate = kDefaultSampleRate;
        float m_volume = 1.0f;
        bool m_playing = false;
        bool m_loop = false;
        bool m_ended = false;
        bool m_showNext = false; // The first one after a jump, whatever its time
        bool m_deterministic = false;
    };

} // namespace mge
