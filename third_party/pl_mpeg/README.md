# pl_mpeg

MPEG-1 video, MP2 audio and MPEG-PS decoder by Dominic Szablewski, from https://github.com/phoboslab/pl_mpeg
(commit c871f2be022ece7ef4f64230b4fb8e1fb9eb6023). The patents on these formats have expired.

Licence: MIT (see the start of `pl_mpeg.h`).

Used by `mge_video` (#532). It is compiled once, with warnings off, through `pl_mpeg_impl.c`.

Changes, each marked with `mge:` in the source. All but the first are for broken files, found by decoding ones
with random bytes under ASan and UBSan:

- `plm_video_decode`: the last frame was lost if a B frame comes after it in the file.
- `plm_demux_seek`: packets of less than 6 bytes were read past their end; numbers that don't fit in a `long`.
- `plm_video_process_macroblock`: motion by half pixels read one row or column past the picture.
- `plm_demux_decode_time`, `plm_video_predict_macroblock`, `plm_video_decode_block`: shifts of negative or too
  big numbers.
