/*
Copyright (c) 2026, Jaume Puig

All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.
3. The name of the author may not be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

/*! \file    aiff-parser-test.cpp
    \brief   Checks that an AIFF input reaches the MXF as little-endian audio with the right BlockAlign.

  ST 382 clause 6: samples are little-endian. Clause 7.2: nBlockAlign for PCM is nChannels
  times the whole bytes of one sample. AIFF stores samples big-endian, and the 80-bit
  sample rate field is IEEE 754 extended (48000 = 1.46484375 x 2^15, exponent 400Eh,
  mantissa BB80000000000000h).
*/

#include <AS_DCP.h>

#include <cstdio>
#include <cstring>
#include <vector>

using namespace ASDCP;

static int s_failures = 0;

static void
check(bool ok, const char* what)
{
  if ( ! ok )
    {
      fprintf(stderr, "FAIL: %s\n", what);
      ++s_failures;
    }
}

static void
put32be(std::vector<byte_t>& v, ui32_t n)
{
  for ( int i = 3; i >= 0; --i )
    v.push_back((byte_t)(n >> (8 * i)));
}

static void
put16be(std::vector<byte_t>& v, ui16_t n)
{
  v.push_back((byte_t)(n >> 8));
  v.push_back((byte_t)n);
}

static void
put_tag(std::vector<byte_t>& v, const char* tag)
{
  v.insert(v.end(), tag, tag + 4);
}

// stereo, 24-bit, 48 kHz, three sample frames; an odd-sized chunk (3 bytes plus a pad byte) comes first
static void
make_aiff(std::vector<byte_t>& v, const byte_t* samples, ui32_t sample_bytes)
{
  put_tag(v, "FORM");
  put32be(v, 0); // patched below
  put_tag(v, "AIFF");

  put_tag(v, "ANNO");
  put32be(v, 3);
  v.push_back('a'); v.push_back('b'); v.push_back('c');
  v.push_back(0); // pad byte

  put_tag(v, "COMM");
  put32be(v, 18);
  put16be(v, 2);                  // channels
  put32be(v, sample_bytes / 6);   // sample frames
  put16be(v, 24);                 // bits per sample
  const byte_t rate[10] = { 0x40, 0x0e, 0xbb, 0x80, 0, 0, 0, 0, 0, 0 };
  v.insert(v.end(), rate, rate + 10);

  put_tag(v, "SSND");
  put32be(v, 8 + sample_bytes);
  put32be(v, 0); // offset
  put32be(v, 0); // block size
  v.insert(v.end(), samples, samples + sample_bytes);

  ui32_t form_size = (ui32_t)v.size() - 8;
  for ( int i = 0; i < 4; ++i )
    v[4 + i] = (byte_t)(form_size >> (8 * (3 - i)));
}

int
main(int, const char**)
{
  // big-endian samples: frame 1 = (010203, 040506), frame 2 = (0708 09, 0a0b0c), frame 3 = (0d0e0f, 101112)
  const byte_t big[18] = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06,
			   0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c,
			   0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12 };
  const byte_t little[18] = { 0x03, 0x02, 0x01, 0x06, 0x05, 0x04,
			      0x09, 0x08, 0x07, 0x0c, 0x0b, 0x0a,
			      0x0f, 0x0e, 0x0d, 0x12, 0x11, 0x10 };

  std::vector<byte_t> file;
  make_aiff(file, big, sizeof(big));

  const char* name = "aiff-parser-test.aiff";
  FILE* f = fopen(name, "wb");
  if ( f == 0 )
    {
      fprintf(stderr, "cannot write %s\n", name);
      return 2;
    }
  fwrite(&file[0], 1, file.size(), f);
  fclose(f);

  PCM::WAVParser parser;
  Result_t result = parser.OpenRead(name, Rational(24, 1));
  check(ASDCP_SUCCESS(result), "the AIFF file opens");

  if ( ASDCP_SUCCESS(result) )
    {
      PCM::AudioDescriptor desc;
      parser.FillAudioDescriptor(desc);

      check(desc.ChannelCount == 2, "2 channels");
      check(desc.QuantizationBits == 24, "24 bits");
      check(desc.AudioSamplingRate.Numerator == 48000 && desc.AudioSamplingRate.Denominator == 1, "48000 Hz");
      check(desc.BlockAlign == 6, "BlockAlign is channels x whole bytes (2 x 3 = 6)");
      check(desc.AvgBps == 288000, "AvgBps is 48000 x 6");

      PCM::FrameBuffer buffer(PCM::CalcFrameBufferSize(desc));
      result = parser.ReadFrame(buffer);
      check(ASDCP_SUCCESS(result), "the first frame reads");
      check(buffer.Size() == sizeof(little), "the frame holds the three sample frames");
      check(buffer.Size() == sizeof(little) && memcmp(buffer.RoData(), little, sizeof(little)) == 0,
	    "samples are little-endian");
    }

  remove(name);

  if ( s_failures == 0 )
    printf("aiff-parser-test: all checks passed\n");

  return s_failures == 0 ? 0 : 1;
}
