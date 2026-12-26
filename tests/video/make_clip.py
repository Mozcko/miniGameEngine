#!/usr/bin/env python3
"""Makes clips/sync.mpg, for tests/video: each frame says which one it is, and each second starts with a
flash and a beep. Needs ffmpeg.

    python3 tests/video/make_clip.py tests/video/clips/sync.mpg
"""
import array
import math
import subprocess
import sys
import tempfile

WIDTH, HEIGHT, RATE, SECONDS, AUDIO_RATE = 160, 96, 25, 4, 44100


def frame(index):
    """The number in binary in the second row of 16x16 blocks, the flash in the rest, and the second in red."""
    flash = 235 if index % RATE < 3 else 40
    red = 40 + 45 * (index // RATE)
    pixels = bytearray()
    for y in range(HEIGHT):
        for x in range(WIDTH):
            row, column = y // 16, x // 16
            if row == 1:
                pixels += bytes([255 if index >> column & 1 else 0] * 3)
            elif row == 5:
                pixels += bytes([red, 40, 40])
            else:
                pixels += bytes([flash] * 3)
    return bytes(pixels)


def sound():
    samples = array.array("h")
    for i in range(SECONDS * AUDIO_RATE):
        on = i % AUDIO_RATE < 0.12 * AUDIO_RATE
        value = 0.5 * math.sin(2 * math.pi * 1000 * i / AUDIO_RATE) if on else 0
        samples.append(int(value * 32767))
    return samples.tobytes()


with tempfile.NamedTemporaryFile(suffix=".raw") as audio:
    audio.write(sound())
    audio.flush()
    subprocess.run(
        ["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{WIDTH}x{HEIGHT}",
         "-r", str(RATE), "-i", "-", "-f", "s16le", "-ar", str(AUDIO_RATE), "-ac", "1", "-i", audio.name,
         "-c:v", "mpeg1video", "-q:v", "5", "-g", "12", "-bf", "2", "-c:a", "mp2", "-b:a", "64k",
         "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:v", "+bitexact", "-f", "mpeg", sys.argv[1]],
        input=b"".join(frame(i) for i in range(SECONDS * RATE)), check=True)
