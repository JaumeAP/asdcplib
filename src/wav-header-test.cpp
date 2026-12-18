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

/*! \file    wav-header-test.cpp
    \brief   Checks the RIFF chunk walk of the WAV header reader.

  The expected values follow the RIFF layout, not the reader: a chunk size does not count
  its pad byte, and a chunk with an odd size is followed by one pad byte so the next chunk
  starts on an even offset. So the data length of a `data` chunk is exactly its size field,
  and an odd-sized chunk before `data` or `fmt ` is skipped together with its pad byte.
*/

#include "Wav.h"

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
put32(std::vector<byte_t>& v, ui32_t n)
{
  for ( int i = 0; i < 4; ++i )
    v.push_back((byte_t)(n >> (8 * i)));
}

static void
put16(std::vector<byte_t>& v, ui16_t n)
{
  v.push_back((byte_t)n);
  v.push_back((byte_t)(n >> 8));
}

static void
put_tag(std::vector<byte_t>& v, const char* tag)
{
  v.insert(v.end(), tag, tag + 4);
}

// A mono 16-bit 48 kHz file. junk_size > 0 puts a LIST chunk of that size (and its pad byte if odd)
// before `fmt `; data_size is the size field of the data chunk, which carries data_size bytes.
static std::vector<byte_t>
make_wav(ui32_t junk_size, ui32_t data_size, ui32_t* expected_data_start)
{
  std::vector<byte_t> v;
  put_tag(v, "RIFF");
  put32(v, 0); // patched below
  put_tag(v, "WAVE");

  if ( junk_size > 0 )
    {
      put_tag(v, "LIST");
      put32(v, junk_size);
      v.insert(v.end(), junk_size, 0x55);
      if ( junk_size % 2 )
	v.push_back(0);
    }

  put_tag(v, "fmt ");
  put32(v, 16);
  put16(v, 1);      // PCM
  put16(v, 1);      // channels
  put32(v, 48000);  // samples per second
  put32(v, 96000);  // average bytes per second
  put16(v, 2);      // block align
  put16(v, 16);     // bits per sample

  put_tag(v, "data");
  put32(v, data_size);
  *expected_data_start = (ui32_t)v.size();
  v.insert(v.end(), data_size, 0xaa);
  if ( data_size % 2 )
    v.push_back(0);

  ui32_t riff_size = (ui32_t)v.size() - 8;
  for ( int i = 0; i < 4; ++i )
    v[4 + i] = (byte_t)(riff_size >> (8 * i));

  return v;
}

static void
run_case(const char* name, ui32_t junk_size, ui32_t data_size)
{
  ui32_t expected_start = 0;
  std::vector<byte_t> v = make_wav(junk_size, data_size, &expected_start);

  Wav::SimpleWaveHeader h;
  ui32_t data_start = 0;
  Result_t result = h.ReadFromBuffer(&v[0], (ui32_t)v.size(), &data_start);

  char msg[160];
  snprintf(msg, sizeof(msg), "%s: reader accepts the file", name);
  check(ASDCP_SUCCESS(result), msg);
  snprintf(msg, sizeof(msg), "%s: data length is the size field (%u), got %u", name, data_size, h.data_len);
  check(h.data_len == data_size, msg);
  snprintf(msg, sizeof(msg), "%s: data starts at %u, got %u", name, expected_start, data_start);
  check(data_start == expected_start, msg);
  snprintf(msg, sizeof(msg), "%s: format fields", name);
  check(h.nchannels == 1 && h.samplespersec == 48000 && h.blockalign == 2 && h.bitspersample == 16, msg);
}

int
main(int, const char**)
{
  run_case("even data, no other chunk", 0, 64);
  run_case("odd data size", 0, 63);
  run_case("odd chunk before fmt", 3, 64);
  run_case("odd chunk before fmt, odd data size", 5, 63);
  run_case("even chunk before fmt", 4, 64);

  if ( s_failures == 0 )
    printf("wav-header-test: all checks passed\n");

  return s_failures == 0 ? 0 : 1;
}
