#include <mge/audio/OggDecoder.h>

#include <mge/core/Log.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>

// From the vendored stb_vorbis (third_party/stb_vorbis), compiled in its own C unit
extern "C" int stb_vorbis_decode_memory(const unsigned char* mem, int len, int* channels, int* sample_rate,
                                        short** output);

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
        const int frames =
            stb_vorbis_decode_memory(data, static_cast<int>(size), &channels, &sampleRate, &pcm);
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

} // namespace mge
