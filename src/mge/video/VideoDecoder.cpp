#include <mge/video/VideoDecoder.h>

#include <mge/core/Log.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

#define PLM_NO_STDIO
#include <pl_mpeg.h>

namespace mge {

    namespace {
        // How many times it may say that it has nothing before the end, in a broken file
        constexpr int kPatience = 256;
        // Seeks to less than this decode from the start, which doesn't depend on finding a key frame
        constexpr double kNearStart = 0.5;
        // The bigger ones would take gigabytes for the frames
        constexpr std::int64_t kMaxPixels = std::int64_t(4096) * 2304;

        // The packets of one of the streams of the file, and what they hold for its decoder
        struct Packets {
            VideoBytes bytes;
            int type;
            plm_demux_t* demux;
            plm_buffer_t* buffer; // Owned by the decoder
            double start;         // Of the video: the second 0

            Packets(VideoBytes data, int packetType)
                : bytes(std::move(data)), type(packetType),
                  // It only reads from this memory, but doesn't say so
                  demux(plm_demux_create(plm_buffer_create_with_memory(
                                             const_cast<std::uint8_t*>(bytes->data()), bytes->size(), 0),
                                         1)),
                  buffer(plm_buffer_create_with_capacity(PLM_BUFFER_DEFAULT_SIZE)),
                  // Also the start for its searches
                  start(std::max(plm_demux_get_start_time(demux, PLM_DEMUX_PACKET_VIDEO_1), 0.0)) {
                plm_buffer_set_load_callback(buffer, &Packets::load, this);
            }
            ~Packets() { plm_demux_destroy(demux); }
            Packets(const Packets&) = delete;
            Packets& operator=(const Packets&) = delete;

            static void load(plm_buffer_t* /*buffer*/, void* user) {
                Packets& self = *static_cast<Packets*>(user);
                if (plm_packet_t* packet = self.next()) self.write(*packet);
            }
            plm_packet_t* next() {
                while (plm_packet_t* packet = plm_demux_decode(demux))
                    if (packet->type == type) return packet;
                plm_buffer_signal_end(buffer);
                return nullptr;
            }
            void write(const plm_packet_t& packet) { plm_buffer_write(buffer, packet.data, packet.length); }
        };

        // Big-endian start codes: 00 00 01 code. The size of the data if there are no more
        std::size_t findStartCode(const std::vector<std::uint8_t>& data, std::size_t from,
                                  std::uint8_t code) {
            for (std::size_t i = from; i + 4 <= data.size(); ++i)
                if (data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 1 && data[i + 3] == code) return i;
            return data.size();
        }

        double readTime(const std::uint8_t* at) {
            const std::uint64_t ticks = (std::uint64_t(at[0] >> 1 & 7) << 30) | (std::uint64_t(at[1]) << 22) |
                                        (std::uint64_t(at[2] >> 1) << 15) | (std::uint64_t(at[3]) << 7) |
                                        std::uint64_t(at[4] >> 1);
            return double(ticks) / 90000.0;
        }

        // The packet of the video at this start code: where its data is, and when its first frame is decoded
        // (negative: it doesn't say)
        struct PacketHeader {
            std::size_t begin = 0;
            std::size_t end = 0;
            double decodeTime = -1.0;
        };
        PacketHeader readHeader(const std::vector<std::uint8_t>& data, std::size_t at) {
            PacketHeader header;
            std::size_t i = at + 6;
            if (i + 12 > data.size()) return {data.size(), data.size(), -1.0};
            header.end = std::min(i + (std::size_t(data[at + 4]) << 8 | data[at + 5]), data.size());
            const std::size_t last = data.size() - 12;
            while (i < last && data[i] == 0xFF) ++i;   // Stuffing
            if (i < last && data[i] >> 6 == 1) i += 2; // Size of the buffer
            if (i <= last && data[i] >> 4 == 2) {
                header.decodeTime = readTime(&data[i]);
                i += 5;
            } else if (i <= last && data[i] >> 4 == 3) {
                header.decodeTime = readTime(&data[i + 5]);
                i += 10;
            } else {
                ++i;
            }
            header.begin = std::min(i, header.end);
            return header;
        }

        // How many frames the video has. Only the first packet and the last ones are read: their times and
        // the frames after them. (pl_mpeg gives the time of the last packet, which may hold the last second.)
        std::int64_t videoFrames(const std::vector<std::uint8_t>& data, double frameRate) {
            constexpr std::uint8_t kVideo = 0xE0;
            constexpr std::uint8_t kPicture = 0x00;
            double first = -1.0;
            for (std::size_t at = findStartCode(data, 0, kVideo); at < data.size() && first < 0.0;) {
                const PacketHeader header = readHeader(data, at);
                first = header.decodeTime;
                at = findStartCode(data, std::max(header.end, at + 4), kVideo);
            }
            if (first < 0.0) return 0;
            for (std::size_t range = std::size_t(64) * 1024;; range *= 4) {
                std::vector<std::uint8_t> pictures; // Start codes may be in two packets
                double last = -1.0;
                std::size_t at = findStartCode(data, data.size() - std::min(range, data.size()), kVideo);
                while (at < data.size()) {
                    const PacketHeader header = readHeader(data, at);
                    if (last < 0.0) last = header.decodeTime;
                    if (last >= 0.0)
                        pictures.insert(pictures.end(), data.begin() + std::ptrdiff_t(header.begin),
                                        data.begin() + std::ptrdiff_t(header.end));
                    at = findStartCode(data, std::max(header.end, at + 4), kVideo);
                }
                if (last < 0.0 && range < data.size()) continue;
                std::int64_t frames = std::llround(std::max(last - first, 0.0) * frameRate);
                for (std::size_t i = findStartCode(pictures, 0, kPicture); i < pictures.size();
                     i = findStartCode(pictures, i + 4, kPicture))
                    ++frames;
                return frames;
            }
        }
    } // namespace

    // --- Pictures ---

    struct VideoDecoder::Source {
        Packets packets;
        plm_video_t* decoder;
        plm_frame_t* frame = nullptr; // Of the decoder
        std::int64_t index = -1;      // Of the frame

        explicit Source(VideoBytes data)
            : packets(std::move(data), PLM_DEMUX_PACKET_VIDEO_1),
              decoder(plm_video_create_with_buffer(packets.buffer, 1)) {}
        ~Source() { plm_video_destroy(decoder); }
        Source(const Source&) = delete;
        Source& operator=(const Source&) = delete;

        bool next() {
            for (int i = 0; i < kPatience; ++i) {
                // It may only know that the last frame is whole once it has seen the end
                const bool ended = plm_video_has_ended(decoder) != 0;
                frame = plm_video_decode(decoder);
                if (frame) {
                    ++index;
                    return true;
                }
                if (ended) break;
            }
            return false;
        }

        bool rewind() {
            plm_video_rewind(decoder);
            plm_demux_rewind(packets.demux);
            index = -1;
            return next();
        }

        // To the last key frame up to this second
        bool toKeyFrame(double seconds, double frameRate) {
            plm_packet_t* packet = plm_demux_seek(packets.demux, seconds, PLM_DEMUX_PACKET_VIDEO_1, 1);
            if (!packet || packet->pts < 0.0) return false;
            // The time of the packet is that of the key frame. The frames that come after it in the file, but
            // before it on screen, need others that weren't decoded: its number says how many there are
            int before = 0;
            for (std::size_t i = 0; i + 6 <= packet->length; ++i) {
                const std::uint8_t* at = packet->data + i;
                if (at[0] == 0 && at[1] == 0 && at[2] == 1 && at[3] == 0) {
                    before = at[4] << 2 | at[5] >> 6;
                    break;
                }
            }
            index = std::llround((packet->pts - packets.start) * frameRate) - before - 1;
            plm_video_rewind(decoder);
            packets.write(*packet);
            for (int i = 0; i <= before; ++i)
                if (!next()) return false;
            return true;
        }
    };

    VideoDecoder::VideoDecoder(std::unique_ptr<Source> source) : m_source(std::move(source)) {}
    VideoDecoder::~VideoDecoder() = default;

    std::unique_ptr<VideoDecoder> VideoDecoder::open(VideoBytes bytes) {
        if (!bytes || bytes->empty()) {
            MGE_LOG_ERROR("Video", "The video is empty");
            return nullptr;
        }
        const VideoBytes data = bytes;
        auto source = std::make_unique<Source>(std::move(bytes));
        plm_video_t* file = source->decoder;
        if (!plm_demux_has_headers(source->packets.demux) || !plm_video_has_header(file)) {
            MGE_LOG_ERROR("Video",
                          "Not an MPEG-1 video (.mpg); see docs/ASSETS.md for how to convert others");
            return nullptr;
        }
        VideoInfo info;
        // Colour is stored for blocks of 2x2 pixels, and only whole ones are decoded
        info.width = plm_video_get_width(file) & ~1;
        info.height = plm_video_get_height(file) & ~1;
        info.frameRate = plm_video_get_framerate(file);
        info.pixelAspect = float(plm_video_get_pixel_aspect_ratio(file));
        if (info.width <= 0 || info.height <= 0 || info.frameRate <= 0.0 ||
            std::int64_t(info.width) * info.height > kMaxPixels) {
            MGE_LOG_ERROR("Video", "Unsupported video: ", info.width, "x", info.height, " at ",
                          info.frameRate, " frames per second");
            return nullptr;
        }
        info.hasAudio = plm_demux_get_num_audio_streams(source->packets.demux) > 0;
        info.seconds = double(std::max<std::int64_t>(videoFrames(*data, info.frameRate), 1)) / info.frameRate;
        std::unique_ptr<VideoDecoder> decoder(new VideoDecoder(std::move(source)));
        decoder->m_info = info;
        return decoder;
    }

    bool VideoDecoder::next() {
        if (!m_source->next()) return false;
        m_time = double(m_source->index) / m_info.frameRate;
        return true;
    }

    bool VideoDecoder::seek(double seconds) {
        // The one that is on screen at that time, not the next one
        const std::int64_t last =
            std::max<std::int64_t>(std::llround(m_info.seconds * m_info.frameRate), 1) - 1;
        const std::int64_t wanted =
            std::clamp<std::int64_t>(std::int64_t(std::max(seconds, 0.0) * m_info.frameRate + 1e-6), 0, last);
        const double time = double(wanted) / m_info.frameRate;
        bool found = time > kNearStart && m_source->toKeyFrame(time, m_info.frameRate);
        if (!found || m_source->index > wanted) found = m_source->rewind();
        while (found && m_source->index < wanted) found = m_source->next();
        m_time = double(m_source->index) / m_info.frameRate;
        return found;
    }

    void VideoDecoder::pixels(std::uint8_t* rgba) const {
        const std::size_t bytes = std::size_t(m_info.width) * std::size_t(m_info.height) * 4;
        if (m_source->frame) plm_frame_to_rgba(m_source->frame, rgba, m_info.width * 4);
        for (std::size_t i = 3; i < bytes; i += 4) rgba[i] = 255;
    }

    // --- Sound ---

    // With its own packets, so that it doesn't wait for the pictures
    struct VideoAudioDecoder::Source {
        Packets packets;
        plm_audio_t* decoder;

        explicit Source(VideoBytes data)
            : packets(std::move(data), PLM_DEMUX_PACKET_AUDIO_1),
              decoder(plm_audio_create_with_buffer(packets.buffer, 1)) {}
        ~Source() { plm_audio_destroy(decoder); }
        Source(const Source&) = delete;
        Source& operator=(const Source&) = delete;

        plm_samples_t* decode() {
            for (int i = 0; i < kPatience; ++i) {
                const bool ended = plm_audio_has_ended(decoder) != 0;
                if (plm_samples_t* samples = plm_audio_decode(decoder)) return samples;
                if (ended) break;
            }
            return nullptr;
        }

        // The next one that is decoded is before this second, or the first one there is
        void seek(double seconds) {
            plm_audio_rewind(decoder);
            plm_packet_t* packet = nullptr;
            if (seconds > kNearStart)
                packet = plm_demux_seek(packets.demux, seconds - 0.1, PLM_DEMUX_PACKET_AUDIO_1, 0);
            if (!packet || packet->pts < 0.0) {
                plm_demux_rewind(packets.demux);
                packet = packets.next();
            }
            if (!packet) return;
            // It counts samples with an int
            if (packet->pts >= 0.0)
                plm_audio_set_time(decoder, std::clamp(packet->pts - packets.start, -3600.0, 36000.0));
            packets.write(*packet);
        }
    };

    std::unique_ptr<VideoAudioDecoder> VideoAudioDecoder::open(VideoBytes bytes, int targetSampleRate) {
        if (!bytes || bytes->empty() || targetSampleRate <= 0) return nullptr;
        auto source = std::make_unique<Source>(std::move(bytes));
        source->seek(0.0);
        if (!source->decode()) return nullptr;
        const int rate = plm_audio_get_samplerate(source->decoder);
        if (rate <= 0) return nullptr;
        std::unique_ptr<VideoAudioDecoder> decoder(new VideoAudioDecoder(std::move(source)));
        decoder->m_sourceRate = rate;
        decoder->m_step = double(rate) / double(targetSampleRate);
        decoder->rewind();
        return decoder;
    }

    VideoAudioDecoder::VideoAudioDecoder(std::unique_ptr<Source> source) : m_source(std::move(source)) {}
    VideoAudioDecoder::~VideoAudioDecoder() = default;

    bool VideoAudioDecoder::rewind() {
        const double start = std::max(m_start.load(std::memory_order_relaxed), 0.0);
        m_samples.clear();
        m_position = 0.0;
        m_silence = 0;
        m_source->seek(start);
        while (plm_samples_t* samples = m_source->decode()) {
            const double offset = (start - samples->time) * double(m_sourceRate);
            if (offset >= double(samples->count)) continue; // All of it is before
            // The sound of the file starts later: silence until then
            if (offset < 0.0) m_silence = std::size_t(std::lround(-offset / m_step));
            m_samples.assign(samples->interleaved, samples->interleaved + std::size_t(samples->count) * 2);
            m_position = std::max(offset, 0.0);
            break;
        }
        return true;
    }

    bool VideoAudioDecoder::refill() {
        plm_samples_t* samples = m_source->decode();
        if (!samples) return false;
        const std::size_t have = m_samples.size() / 2;
        if (have > 0) {
            // Interpolation spans the border between blocks
            m_samples.erase(m_samples.begin(), m_samples.begin() + std::ptrdiff_t((have - 1) * 2));
            m_position -= double(have - 1);
        }
        m_samples.insert(m_samples.end(), samples->interleaved,
                         samples->interleaved + std::size_t(samples->count) * 2);
        return true;
    }

    std::size_t VideoAudioDecoder::read(float* out, std::size_t frames) {
        const std::size_t silent = std::min(frames, m_silence);
        std::fill_n(out, silent * 2, 0.0f);
        m_silence -= silent;
        for (std::size_t written = silent; written < frames; ++written) {
            // Between the source frames i and i + 1
            while (m_position + 1.0 >= double(m_samples.size() / 2))
                if (!refill()) return written;
            const std::size_t i = std::size_t(m_position);
            const float t = float(m_position - double(i));
            for (std::size_t c = 0; c < 2; ++c) {
                const float a = m_samples[i * 2 + c];
                const float b = m_samples[i * 2 + 2 + c];
                out[written * 2 + c] = a + (b - a) * t;
            }
            m_position += m_step;
        }
        return frames;
    }

} // namespace mge
