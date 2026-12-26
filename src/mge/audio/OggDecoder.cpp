#include <mge/audio/OggDecoder.h>

#include <mge/core/Log.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>

// From the vendored stb_vorbis (third_party/stb_vorbis/stb_vorbis_impl.c), compiled in its own C unit
extern "C" int mgeDecodeVorbisMemory(const unsigned char* mem, int len, int* channels, int* sampleRate,
                                     short** output);
extern "C" void* mgeVorbisOpen(const unsigned char* mem, int len, int* channels, int* sampleRate);
extern "C" int mgeVorbisRead(void* handle, float* out, int channels, int frames);
extern "C" int mgeVorbisRewind(void* handle);
extern "C" int mgeVorbisFrames(void* handle);
extern "C" void mgeVorbisClose(void* handle);

namespace mge {

    std::optional<Sample> decodeOgg(const std::uint8_t* data, std::size_t size, int targetSampleRate) {
        if (!data || size == 0 || size > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
            targetSampleRate <= 0) {
            MGE_LOG_ERROR("Audio", "decodeOgg: invalid input");
            return std::nullopt;
        }
        int channels = 0;
        int sampleRate = 0;
        short* pcm = nullptr;
        const int frames = mgeDecodeVorbisMemory(data, static_cast<int>(size), &channels, &sampleRate, &pcm);
        if (frames <= 0 || !pcm || channels <= 0 || sampleRate <= 0) {
            std::free(pcm);
            MGE_LOG_ERROR("Audio", "decodeOgg: not a valid Ogg Vorbis stream");
            return std::nullopt;
        }

        // Same conversion as loadWav: float32 at the mixer's rate, at most 2 channels
        const SDL_AudioSpec source{SDL_AUDIO_S16, channels, sampleRate};
        const int outChannels = std::min(channels, 2);
        const SDL_AudioSpec target{SDL_AUDIO_F32, outChannels, targetSampleRate};
        const int byteCount = frames * channels * static_cast<int>(sizeof(short));
        Uint8* converted = nullptr;
        int convertedLength = 0;
        const bool ok = SDL_ConvertAudioSamples(&source, reinterpret_cast<const Uint8*>(pcm), byteCount,
                                                &target, &converted, &convertedLength);
        std::free(pcm); // stb_vorbis allocates with malloc
        if (!ok) {
            MGE_LOG_ERROR("Audio", "decodeOgg: conversion failed: ", SDL_GetError());
            return std::nullopt;
        }
        Sample sample;
        sample.channels = outChannels;
        sample.data.resize(static_cast<std::size_t>(convertedLength) / sizeof(float));
        std::memcpy(sample.data.data(), converted, sample.data.size() * sizeof(float));
        SDL_free(converted);
        return sample;
    }

    namespace {
        constexpr std::size_t kSourceBlock = 4096; // Source frames decoded per refill
    }

    std::unique_ptr<VorbisStreamDecoder> VorbisStreamDecoder::open(std::vector<std::uint8_t> bytes,
                                                                   int targetSampleRate) {
        if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
            targetSampleRate <= 0) {
            MGE_LOG_ERROR("Audio", "VorbisStreamDecoder: invalid input");
            return nullptr;
        }
        std::unique_ptr<VorbisStreamDecoder> d(new VorbisStreamDecoder());
        d->m_bytes = std::move(bytes);
        int channels = 0, rate = 0;
        d->m_handle = mgeVorbisOpen(d->m_bytes.data(), static_cast<int>(d->m_bytes.size()), &channels, &rate);
        if (!d->m_handle || channels <= 0 || rate <= 0) {
            MGE_LOG_ERROR("Audio", "VorbisStreamDecoder: not a valid Ogg Vorbis stream");
            return nullptr;
        }
        d->m_channels = std::min(channels, 2);
        d->m_sourceRate = rate;
        d->m_step = double(rate) / double(targetSampleRate);
        d->m_source.assign((kSourceBlock + 1) * std::size_t(d->m_channels), 0.0f);
        return d;
    }

    VorbisStreamDecoder::~VorbisStreamDecoder() {
        if (m_handle) mgeVorbisClose(m_handle);
    }

    float VorbisStreamDecoder::seconds() const {
        return m_handle ? float(double(mgeVorbisFrames(m_handle)) / double(m_sourceRate)) : 0.0f;
    }

    bool VorbisStreamDecoder::rewind() {
        if (!m_handle || mgeVorbisRewind(m_handle) == 0) return false;
        m_sourceFrames = 0;
        m_position = 0.0;
        m_endOfData = false;
        return true;
    }

    bool VorbisStreamDecoder::refill() {
        if (m_endOfData) return false;
        const std::size_t ch = std::size_t(m_channels);
        // Keep the last frame (interpolation spans the block boundary)
        std::size_t keep = 0;
        if (m_sourceFrames > 0) {
            std::copy_n(m_source.begin() + std::ptrdiff_t((m_sourceFrames - 1) * ch), ch, m_source.begin());
            m_position -= double(m_sourceFrames - 1);
            keep = 1;
        }
        const int got = mgeVorbisRead(m_handle, m_source.data() + keep * ch, m_channels, int(kSourceBlock));
        if (got <= 0) {
            m_endOfData = true;
            m_sourceFrames = keep;
            return false;
        }
        m_sourceFrames = keep + std::size_t(got);
        return true;
    }

    std::size_t VorbisStreamDecoder::read(float* out, std::size_t frames) {
        if (!m_handle) return 0;
        const std::size_t ch = std::size_t(m_channels);
        std::size_t written = 0;
        while (written < frames) {
            // Need source frames i and i + 1 around the position
            while (m_sourceFrames < 2 || m_position + 1.0 >= double(m_sourceFrames)) {
                if (!refill()) {
                    // End of data: the last frame, once, then stop
                    if (m_sourceFrames >= 1 && m_position < double(m_sourceFrames)) {
                        const std::size_t i = std::min(std::size_t(m_position), m_sourceFrames - 1);
                        for (std::size_t c = 0; c < ch; ++c) out[written * ch + c] = m_source[i * ch + c];
                        ++written;
                        m_position = double(m_sourceFrames);
                    }
                    return written;
                }
            }
            const std::size_t i = std::size_t(m_position);
            const float t = float(m_position - double(i));
            for (std::size_t c = 0; c < ch; ++c) {
                const float a = m_source[i * ch + c];
                const float b = m_source[(i + 1) * ch + c];
                out[written * ch + c] = a + (b - a) * t;
            }
            ++written;
            m_position += m_step;
        }
        return written;
    }

} // namespace mge
