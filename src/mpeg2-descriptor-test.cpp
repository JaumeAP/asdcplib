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

/*! \file    mpeg2-descriptor-test.cpp
    \brief   Checks MaxGOP and BPictureCount of the MPEG-2 video descriptor.

  ST 381-1 Table 7 gives both properties as Uint16, length 2, big-endian like all MXF
  integers. A descriptor that carries MaxGOP = 300 and BPictureCount = 2 must therefore
  hold the bytes 00 02 01 2c and 00 02 00 02 after their local tags, and read back.
*/

#include "Metadata.h"

#include <cstdio>
#include <cstring>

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

static bool
contains(const byte_t* buf, ui32_t len, const byte_t* pattern, ui32_t pattern_len)
{
  for ( ui32_t i = 0; i + pattern_len <= len; ++i )
    if ( memcmp(buf + i, pattern, pattern_len) == 0 )
      return true;

  return false;
}

int
main(int, const char**)
{
  const Dictionary* dict = &DefaultSMPTEDict();
  MXF::Primer primer(dict);
  primer.ClearTagList();

  MXF::MPEG2VideoDescriptor out(dict);
  out.m_Lookup = &primer;
  out.MaxGOP = 300;
  out.BPictureCount = 2;

  MPEG2::FrameBuffer buffer(4096);
  Result_t result = out.WriteToBuffer(buffer);
  check(ASDCP_SUCCESS(result), "the descriptor is written");

  const byte_t max_gop[] = { 0x00, 0x02, 0x01, 0x2c };
  const byte_t b_count[] = { 0x00, 0x02, 0x00, 0x02 };
  check(contains(buffer.RoData(), buffer.Size(), max_gop, sizeof(max_gop)), "MaxGOP 300 is length 2, value 012c");
  check(contains(buffer.RoData(), buffer.Size(), b_count, sizeof(b_count)), "BPictureCount 2 is length 2, value 0002");

  MXF::MPEG2VideoDescriptor in(dict);
  in.m_Lookup = &primer;
  result = in.InitFromBuffer(buffer.RoData(), buffer.Size());
  check(ASDCP_SUCCESS(result), "the descriptor is read back");
  check(! in.MaxGOP.empty() && in.MaxGOP.get() == 300, "MaxGOP reads back as 300");
  check(! in.BPictureCount.empty() && in.BPictureCount.get() == 2, "BPictureCount reads back as 2");

  if ( s_failures == 0 )
    printf("mpeg2-descriptor-test: all checks passed\n");

  return s_failures == 0 ? 0 : 1;
}
