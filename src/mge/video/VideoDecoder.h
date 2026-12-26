#pragma once

#include <mge/synth/AudioStream.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// MPEG-1 video with MP2 sound in an MPEG program stream (.mpg), which ffmpeg writes:
//   ffmpeg -i in.mp4 -c:v mpeg1video -q:v 4 -c:a mp2 -b:a 128k -f mpeg out.mpg
// These are the two halves of VideoPlayer, which is what games use. Each belongs to one thread at a time.
namespace mge {

    struct VideoInfo {
        int width = 0; // Pixels
        int height = 0;
        // How wide a pixel is for its height; 1 in almost every file
        float pixelAspect = 1.0f;
        double frameRate = 0.0; // Frames per second
        double seconds = 0.0;
        bool hasAudio = false;
    };

    // The compressed file, which both decoders read
    using VideoBytes = std::shared_ptr<const std::vector<std::uint8_t>>;

    class VideoDecoder {
    public:
        // nullptr (and a log) if there is no such video in the data
        static std::unique_ptr<VideoDecoder> open(VideoBytes bytes);
        ~VideoDecoder();
        VideoDecoder(const VideoDecoder&) = delete;
        VideoDecoder& operator=(const VideoDecoder&) = delete;

        const VideoInfo& info() const { return m_info; }
        // Decodes the next frame; false at the end
        bool next();
        // Goes to the frame that is shown at this second and decodes it, false if there is none. It has to
        // decode those since the key frame before it: files that jump a lot need more of these (-g 12)
        bool seek(double seconds);
        // When the decoded frame is shown
        double time() const { return m_time; }
        // The decoded frame as RGBA8, row 0 at the top: width x height x 4 bytes
        void pixels(std::uint8_t* rgba) const;

    private:
        struct Source;
        explicit VideoDecoder(std::unique_ptr<Source> source);

        std::unique_ptr<Source> m_source;
        VideoInfo m_info;
        double m_time = 0.0;
    };

    // The sound of the video, for an AudioStream: at the sample rate of the mixer, and from the second 0 of
    // the video (the file may start one of them later).
    class VideoAudioDecoder final : public StreamDecoder {
    public:
        // nullptr if there is none
        static std::unique_ptr<VideoAudioDecoder> open(VideoBytes bytes, int targetSampleRate);
        ~VideoAudioDecoder() override;
        VideoAudioDecoder(const VideoAudioDecoder&) = delete;
        VideoAudioDecoder& operator=(const VideoAudioDecoder&) = delete;

        int channels() const override { return 2; }
        std::size_t read(float* out, std::size_t frames) override;
        // To the start: that of the video, or the one that was set
        bool rewind() override;
        // From any thread. Then AudioStream::restart()
        void setStart(double seconds) { m_start.store(seconds, std::memory_order_relaxed); }
        int sourceSampleRate() const { return m_sourceRate; }

    private:
        struct Source;
        explicit VideoAudioDecoder(std::unique_ptr<Source> source);
        bool refill(); // Keeps the last source frame, decodes more after it

        std::unique_ptr<Source> m_source;
        std::atomic<double> m_start{0.0};
        int m_sourceRate = 0;
        double m_step = 1.0;          // Source frames per output frame
        std::vector<float> m_samples; // Decoded source frames, interleaved
        std::size_t m_silence = 0;    // Output frames before them
        double m_position = 0.0;      // In source frames, relative to m_samples[0]
    };

} // namespace mge
