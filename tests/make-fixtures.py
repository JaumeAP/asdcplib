#!/usr/bin/env python3
# Copyright (c) 2026, Jaume Puig. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
# 1. Redistributions of source code must retain the above copyright
#    notice, this list of conditions and the following disclaimer.
# 2. Redistributions in binary form must reproduce the above copyright
#    notice, this list of conditions and the following disclaimer in the
#    documentation and/or other materials provided with the distribution.
# 3. The name of the author may not be used to endorse or promote products
#    derived from this software without specific prior written permission.
#
# THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
# IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
# OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
# IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
# INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
# NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
# DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
# THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
# THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

"""Generate the small media fixtures the src/*-tst.sh scripts read.

The scripts were written for CineCert's DCPd1-M1 test material, which is not
distributed. These files have the names and formats the scripts expect:

  DCPd1-M1/MM_2k_XYZ_NNNNNN.j2c  2 DCI 2K JPEG 2000 codestreams (colour bars), 24 fps
  DCPd1-M1.wav                   48 kHz, 24-bit, 6-channel PCM, 4 whole 24 fps frames
  DCPd1-M1.mpg                   MPEG-2 MP@HL elementary stream, 1920x1080, 24 fps, 12 frames

The WAV file is written here from the RIFF/WAVE layout (WAVEFORMATEX with
cbSize 0); the video files are encoded by ffmpeg (mpeg2video and libopenjpeg
with the cinema2k profile). Run from the repository root:
  python3 tests/make-fixtures.py
"""

import math
import shutil
import struct
import subprocess
import sys
from pathlib import Path

PREFIX = "DCPd1-M1"
FRAMES = 12  # half a second at 24 fps: one GOP
J2K_FRAMES = 2
WAV_FRAMES = 4
SAMPLE_RATE = 48000
CHANNELS = 6
BITS = 24


def write_wav(path):
    """Write a sine per channel (different frequency each) as little-endian 24-bit PCM."""
    samples = SAMPLE_RATE * WAV_FRAMES // 24
    block_align = CHANNELS * BITS // 8
    data = bytearray()
    for n in range(samples):
        for ch in range(CHANNELS):
            value = int(0.25 * 8388607 * math.sin(2 * math.pi * 250 * (ch + 1) * n / SAMPLE_RATE))
            data += struct.pack("<i", value)[:3]
    fmt = struct.pack("<HHIIHHH", 1, CHANNELS, SAMPLE_RATE, SAMPLE_RATE * block_align,
                      block_align, BITS, 0)
    body = b"WAVE" + b"fmt " + struct.pack("<I", len(fmt)) + fmt \
        + b"data" + struct.pack("<I", len(data)) + bytes(data)
    path.write_bytes(b"RIFF" + struct.pack("<I", len(body)) + body)


def ffmpeg(*args):
    subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", *args], check=True)


def write_mpeg(path):
    ffmpeg("-f", "lavfi", "-i", f"smptehdbars=size=1920x1080:rate=24:duration={FRAMES / 24}",
           "-c:v", "mpeg2video", "-profile:v", "main", "-level:v", "high",
           "-pix_fmt", "yuv420p", "-g", "12", "-bf", "2", "-b:v", "500k",
           "-flags", "+bitexact", "-fflags", "+bitexact", "-f", "mpeg2video", str(path))


def write_j2k(folder):
    if folder.exists():
        shutil.rmtree(folder)
    folder.mkdir()
    ffmpeg("-f", "lavfi", "-i", f"smptehdbars=size=2048x1080:rate=24:duration={J2K_FRAMES / 24}",
           "-c:v", "libopenjpeg", "-format", "j2k", "-profile:v", "cinema2k", "-cinema_mode", "2k_24",
           "-pix_fmt", "xyz12le", "-flags", "+bitexact", "-fflags", "+bitexact",
           "-start_number", "0", "-f", "image2", str(folder / "MM_2k_XYZ_%06d.j2c"))


def main():
    here = Path(__file__).resolve().parent
    write_wav(here / f"{PREFIX}.wav")
    write_mpeg(here / f"{PREFIX}.mpg")
    write_j2k(here / PREFIX)
    return 0


if __name__ == "__main__":
    sys.exit(main())
