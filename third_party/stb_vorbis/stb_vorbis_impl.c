// Single compilation unit for the vendored stb_vorbis (see README.md). Built with warnings disabled.
#include "stb_vorbis.c"

// Engine-facing entry point with an engine-style name (keeps stb's snake_case out of src/, see OggDecoder.cpp)
int mgeDecodeVorbisMemory(const unsigned char* mem, int len, int* channels, int* sampleRate, short** output) {
    return stb_vorbis_decode_memory(mem, len, channels, sampleRate, output);
}
