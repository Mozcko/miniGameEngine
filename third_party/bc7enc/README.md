# bc7enc

BC7 encoder and decoder by Richard Geldreich, Jr., from https://github.com/richgel999/bc7enc_rdo
(commit b9438627eef73a1157e84201b6fa6eb2ffd6d9f0): `bc7enc.cpp/.h` and `bc7decomp.cpp/.h`, copied unmodified.

Licence: MIT or public domain (Unlicense), at your choice (see `LICENSE`; the repository's other files, which are
not copied here, have their own licences).

- `bc7decomp` is compiled into `mge_graphics`: `Texture2D` decodes a BC7 KTX2 to RGBA8 when the GPU can't sample
  BC7, when the file is stored top-down, or when a CPU copy is kept (#385).
- `bc7enc` is compiled into the `mge` CLI only (`mge texture compress`, `mge pack --compress-textures`).

Both are compiled with warnings off.
