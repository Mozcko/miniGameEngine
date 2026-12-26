// Single compilation unit for the vendored stb_vorbis (see README.md). Built with warnings disabled.
#include "stb_vorbis.c"

// Engine-facing entry point with an engine-style name (keeps stb's snake_case out of src/, see OggDecoder.cpp)
int mgeDecodeVorbisMemory(const unsigned char* mem, int len, int* channels, int* sampleRate, short** output) {
    return stb_vorbis_decode_memory(mem, len, channels, sampleRate, output);
}

// Incremental decoding for streamed music (#218): open once, read blocks of float frames, rewind to loop
void* mgeVorbisOpen(const unsigned char* mem, int len, int* channels, int* sampleRate) {
    int error = 0;
    stb_vorbis* v = stb_vorbis_open_memory(mem, len, &error, NULL);
    if (!v) return NULL;
    stb_vorbis_info info = stb_vorbis_get_info(v);
    *channels = info.channels;
    *sampleRate = (int)info.sample_rate;
    return v;
}

int mgeVorbisRead(void* handle, float* out, int channels, int frames) {
    return stb_vorbis_get_samples_float_interleaved((stb_vorbis*)handle, channels, out, frames * channels);
}

int mgeVorbisFrames(void* handle) {
    return (int)stb_vorbis_stream_length_in_samples((stb_vorbis*)handle);
}

int mgeVorbisRewind(void* handle) {
    return stb_vorbis_seek_start((stb_vorbis*)handle);
}

void mgeVorbisClose(void* handle) {
    stb_vorbis_close((stb_vorbis*)handle);
}
