# stb_vorbis

Ogg Vorbis decoder by Sean Barrett, from https://github.com/nothings/stb
(commit 6b5799bae8a1fe3792691ef4b72ae26434c3e799), copied unmodified.

Licence: public domain or MIT, at your choice (see the end of `stb_vorbis.c`).

Used by `mge_audio` to load `.ogg` sound effects (#235). It is compiled once, with warnings off, through
`stb_vorbis_impl.c`; engine code only declares the one function it calls (`src/mge/audio/OggDecoder.cpp`).
It is vendored rather than taken from the system stb packages because Ubuntu's `libstb-dev` does not ship it.
