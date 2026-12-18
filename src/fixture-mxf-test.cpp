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
/*! \file    fixture-mxf-test.cpp
    \brief   Wraps the tests/ fixtures and checks the MXF bytes against the standards.

  The WAV and MPEG-2 fixtures are wrapped with the SMPTE label set, then the file is
  walked as a sequence of KLV packets with a BER decoder written here, independent of
  asdcplib. Expected values come from the standards and from the fixtures' own headers:
  ST 379-1 Table 2 (essence element key bytes 1-12), ST 382 Table 1 and 6.5.5-6.5.6
  (wave element key, 4-byte BER length, element value), ST 381-1 6.1 (MPEG picture
  element key). With AS-02, the WAV fixture is also clip-wrapped and checked against
  ST 382 6.5.5-6.5.6 (8-byte BER length, one element holding all the wave data). The
  fixture folder is $TEST_FILES (make check sets ../tests); the MXF files are written
  to the current directory and removed. The parsers are also checked for ReadFrame
  straight after OpenRead and for a second pass after Reset().
*/

#include <AS_DCP.h>
#ifdef TEST_AS_02
#include <AS_02.h>
#include <Metadata.h>

namespace ASDCP {
  // libasdcp, declared in AS_DCP_internal.h, which a program outside the library cannot include
  Result_t PCM_ADesc_to_MD(PCM::AudioDescriptor& ADesc, MXF::WaveAudioDescriptor* ADescObj);
}
#endif

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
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

static bool
read_file(const std::string& path, std::vector<ui8_t>& out)
{
  FILE* f = fopen(path.c_str(), "rb");
  if ( f == 0 )
    return false;

  ui8_t buf[65536];
  size_t n;
  out.clear();
  while ( ( n = fread(buf, 1, sizeof(buf), f) ) > 0 )
    out.insert(out.end(), buf, buf + n);

  fclose(f);
  return true;
}

struct MXFPacket { size_t key_at; size_t length_size; ui64_t length; size_t value_at; };

// Splits a whole file into top-level KLV packets (ST 377-1: an MXF file is a sequence of
// KLV packets). Accepts short and long BER forms. Returns false if the file does not split.
static bool
split_klv(const std::vector<ui8_t>& file, std::vector<MXFPacket>& packets)
{
  size_t p = 0;
  packets.clear();
  while ( p < file.size() )
    {
      if ( file.size() - p < 17 || file[p] != 0x06 || file[p + 1] != 0x0e || file[p + 2] != 0x2b || file[p + 3] != 0x34 )
	return false;

      MXFPacket k;
      k.key_at = p;
      ui8_t first = file[p + 16];
      ui64_t length = 0;
      size_t length_size = 1;
      if ( first & 0x80 )
	{
	  size_t extra = first & 0x7f;
	  if ( extra == 0 || extra > 8 || file.size() - p < 17 + extra )
	    return false;
	  for ( size_t i = 0; i < extra; ++i )
	    length = ( length << 8 ) | file[p + 17 + i];
	  length_size += extra;
	}
      else
	{
	  length = first;
	}

      k.length_size = length_size;
      k.length = length;
      k.value_at = p + 16 + length_size;
      if ( length > file.size() - k.value_at )
	return false;

      packets.push_back(k);
      p = k.value_at + (size_t)length;
    }
  return true;
}

// ST 379-1 Table 2, bytes 1-7 and 9-12 (byte 8 is the registry version, any value)
static bool
is_gc_element_key(const ui8_t* key)
{
  static const ui8_t prefix[12] = { 0x06, 0x0e, 0x2b, 0x34, 0x01, 0x02, 0x01, 0x00, 0x0d, 0x01, 0x03, 0x01 };
  for ( int i = 0; i < 12; ++i )
    if ( i != 7 && key[i] != prefix[i] )
      return false;
  return true;
}

// Reads an MXF file and keeps the generic container essence elements of one item type
// (byte 13: 15h picture, 16h sound). Fails if the file does not split into KLV packets.
static bool
gc_elements(const std::string& path, ui8_t item_type, std::vector<ui8_t>& mxf, std::vector<MXFPacket>& elements)
{
  std::vector<MXFPacket> packets;
  if ( ! read_file(path, mxf) || ! split_klv(mxf, packets) )
    return false;

  elements.clear();
  for ( size_t i = 0; i < packets.size(); ++i )
    {
      const ui8_t* key = &mxf[packets[i].key_at];
      if ( is_gc_element_key(key) && key[12] == item_type )
	elements.push_back(packets[i]);
    }
  return true;
}

// ST 379-1 7.1: one element per item (byte 14 = 01h), the expected element type (byte 15),
// and an element number (byte 16) below 80h that stays the same through the container
static bool
element_keys_ok(const std::vector<ui8_t>& mxf, const std::vector<MXFPacket>& elements, ui8_t element_type)
{
  for ( size_t i = 0; i < elements.size(); ++i )
    {
      const ui8_t* key = &mxf[elements[i].key_at];
      if ( key[13] != 0x01 || key[14] != element_type || key[15] >= 0x80 || key[15] != mxf[elements[0].key_at + 15] )
	return false;
    }
  return ! elements.empty();
}

// true if every element has a BER long form length of the given size (83h: 4 bytes, 87h: 8)
static bool
element_lengths_ok(const std::vector<ui8_t>& mxf, const std::vector<MXFPacket>& elements, size_t length_size)
{
  for ( size_t i = 0; i < elements.size(); ++i )
    if ( elements[i].length_size != length_size || mxf[elements[i].key_at + 16] != 0x80 + length_size - 1 )
      return false;
  return ! elements.empty();
}

static std::vector<ui8_t>
element_values(const std::vector<ui8_t>& mxf, const std::vector<MXFPacket>& elements)
{
  std::vector<ui8_t> joined;
  for ( size_t i = 0; i < elements.size(); ++i )
    joined.insert(joined.end(), mxf.begin() + elements[i].value_at, mxf.begin() + elements[i].value_at + (size_t)elements[i].length);
  return joined;
}

static std::string
fixture_dir()
{
  const char* dir = getenv("TEST_FILES");
  return dir ? dir : "../tests";
}

static WriterInfo
smpte_info()
{
  WriterInfo info;
  info.LabelSetType = LS_MXF_SMPTE;
  Kumu::GenRandomUUID(info.AssetUUID);
  return info;
}

// The WAV fixture, parsed here from the RIFF layout, not by asdcplib
struct WavFixture
{
  std::vector<ui8_t> data;
  ui32_t sample_rate;
  ui32_t block_align;
  WavFixture() : sample_rate(0), block_align(0) {}
};

static bool
load_wav_fixture(const std::string& path, WavFixture& fixture)
{
  std::vector<ui8_t> wav;
  if ( ! read_file(path, wav) || wav.size() < 12 || memcmp(&wav[0], "RIFF", 4) != 0 || memcmp(&wav[8], "WAVE", 4) != 0 )
    return false;

  size_t p = 12;
  while ( p + 8 <= wav.size() )
    {
      ui32_t size = wav[p + 4] | (wav[p + 5] << 8) | (wav[p + 6] << 16) | ((ui32_t)wav[p + 7] << 24);
      if ( memcmp(&wav[p], "fmt ", 4) == 0 && size >= 16 && p + 8 + 16 <= wav.size() )
	{
	  const ui8_t* f = &wav[p + 8];
	  fixture.sample_rate = f[4] | (f[5] << 8) | (f[6] << 16) | ((ui32_t)f[7] << 24);
	  fixture.block_align = f[12] | (f[13] << 8);
	}
      if ( memcmp(&wav[p], "data", 4) == 0 )
	{
	  if ( fixture.block_align == 0 || size > wav.size() - (p + 8) )
	    return false;
	  fixture.data.assign(wav.begin() + p + 8, wav.begin() + p + 8 + size);
	  return true;
	}
      p += 8 + size + (size & 1);
    }
  return false;
}

// Number of pictures in an MPEG-2 elementary stream: picture start codes 00 00 01 00
static ui32_t
count_pictures(const std::vector<ui8_t>& ves)
{
  ui32_t count = 0;
  for ( size_t i = 0; i + 3 < ves.size(); ++i )
    if ( ves[i] == 0 && ves[i + 1] == 0 && ves[i + 2] == 1 && ves[i + 3] == 0 )
      ++count;
  return count;
}

static void
check_wav_elements()
{
  const std::string in = fixture_dir() + "/DCPd1-M1.wav";
  const std::string out = "fixture-mxf-test-wav.mxf";
  remove(out.c_str());

  WavFixture fixture;
  PCM::WAVParser parser;
  PCM::AudioDescriptor desc;
  bool ready = load_wav_fixture(in, fixture)
    && ASDCP_SUCCESS(parser.OpenRead(in, EditRate_24)) && ASDCP_SUCCESS(parser.FillAudioDescriptor(desc));
  check(ready, "wav: open the fixture");
  if ( ! ready )
    return;

  PCM::MXFWriter writer;
  PCM::FrameBuffer frame(PCM::CalcFrameBufferSize(desc));
  check(ASDCP_SUCCESS(writer.OpenWrite(out, smpte_info(), desc)), "wav: open the MXF writer");
  while ( ASDCP_SUCCESS(parser.ReadFrame(frame)) )
    check(ASDCP_SUCCESS(writer.WriteFrame(frame)), "wav: write a frame");
  check(ASDCP_SUCCESS(writer.Finalize()), "wav: finalize");

  std::vector<ui8_t> mxf;
  std::vector<MXFPacket> elements;
  check(gc_elements(out, 0x16, mxf, elements), "wav: the MXF file is a sequence of KLV packets");

  const size_t frame_bytes = fixture.sample_rate / EditRate_24.Numerator * fixture.block_align;
  bool sizes_ok = true;
  for ( size_t i = 0; i < elements.size(); ++i )
    sizes_ok = sizes_ok && elements[i].length == frame_bytes;

  check(elements.size() == fixture.data.size() / frame_bytes, "wav: one sound element per 24 fps frame");
  // ST 382 Table 1: wave frame-wrapped element (01h)
  check(element_keys_ok(mxf, elements, 0x01), "wav: element key bytes 13-16 (ST 382 Table 1)");
  // ST 382 6.5.5: 4-byte BER long form (83h.xx.yy.zz), one frame of samples each
  check(element_lengths_ok(mxf, elements, 4) && sizes_ok, "wav: element length is 83h plus 3 bytes and one frame of samples (ST 382 6.5.5)");
  // ST 382 6.5.6: the element values are the wave audio data, frame after frame
  check(element_values(mxf, elements) == fixture.data, "wav: element values are the wave data (ST 382 6.5.6)");

  // the parser has reached the end: two more passes after Reset() read every frame again
  ui32_t second_pass = 0, third_pass = 0;
  check(ASDCP_SUCCESS(parser.Reset()), "wav: reset");
  while ( ASDCP_SUCCESS(parser.ReadFrame(frame)) )
    ++second_pass;
  check(ASDCP_SUCCESS(parser.Reset()), "wav: reset again");
  while ( ASDCP_SUCCESS(parser.ReadFrame(frame)) )
    ++third_pass;
  check(second_pass == elements.size() && third_pass == second_pass, "wav: Reset() after the end of the data rewinds");
  remove(out.c_str());
}

static void
check_mpeg_elements()
{
  const std::string in = fixture_dir() + "/DCPd1-M1.mpg";
  const std::string out = "fixture-mxf-test-mpeg.mxf";
  remove(out.c_str());

  std::vector<ui8_t> ves;
  MPEG2::Parser parser;
  MPEG2::VideoDescriptor desc;
  // no Reset() here: ReadFrame must work straight after OpenRead
  bool ready = read_file(in, ves) && ASDCP_SUCCESS(parser.OpenRead(in)) && ASDCP_SUCCESS(parser.FillVideoDescriptor(desc));
  check(ready, "mpeg: open the fixture");
  if ( ! ready )
    return;

  MPEG2::MXFWriter writer;
  MPEG2::FrameBuffer frame(4 * Kumu::Megabyte);
  check(ASDCP_SUCCESS(writer.OpenWrite(out, smpte_info(), desc)), "mpeg: open the MXF writer");
  ui32_t frames = 0;
  while ( ASDCP_SUCCESS(parser.ReadFrame(frame)) )
    {
      check(ASDCP_SUCCESS(writer.WriteFrame(frame)), "mpeg: write a frame");
      ++frames;
    }
  check(ASDCP_SUCCESS(writer.Finalize()), "mpeg: finalize");

  ui32_t second_pass = 0;
  check(ASDCP_SUCCESS(parser.Reset()), "mpeg: reset");
  while ( ASDCP_SUCCESS(parser.ReadFrame(frame)) )
    ++second_pass;
  check(second_pass == frames, "mpeg: Reset() rewinds to the first frame");

  std::vector<ui8_t> mxf;
  std::vector<MXFPacket> elements;
  check(gc_elements(out, 0x15, mxf, elements), "mpeg: the MXF file is a sequence of KLV packets");

  // ST 381-1 5.1.2: one video access unit per content package
  check(frames == count_pictures(ves) && elements.size() == frames, "mpeg: one picture element per frame");
  // ST 381-1 6.1: frame wrapped picture element (05h)
  check(element_keys_ok(mxf, elements, 0x05), "mpeg: element key bytes 13-16 (ST 381-1 6.1)");
  // ST 381-1 6.1.4: 4-byte BER long form length (83h)
  check(element_lengths_ok(mxf, elements, 4), "mpeg: element length is 83h plus 3 bytes (ST 381-1 6.1.4)");
  check(element_values(mxf, elements) == ves, "mpeg: the elements hold the whole elementary stream");
  remove(out.c_str());
}

#ifdef TEST_AS_02
static void
check_as02_wav_clip()
{
  const std::string in = fixture_dir() + "/DCPd1-M1.wav";
  const std::string out = "fixture-mxf-test-as02-wav.mxf";
  remove(out.c_str());

  WavFixture fixture;
  PCM::WAVParser parser;
  PCM::AudioDescriptor desc;
  bool ready = load_wav_fixture(in, fixture)
    && ASDCP_SUCCESS(parser.OpenRead(in, EditRate_24)) && ASDCP_SUCCESS(parser.FillAudioDescriptor(desc));
  check(ready, "as-02 wav: open the fixture");
  if ( ! ready )
    return;

  MXF::WaveAudioDescriptor* essence_descriptor = new MXF::WaveAudioDescriptor(&DefaultSMPTEDict());
  check(ASDCP_SUCCESS(PCM_ADesc_to_MD(desc, essence_descriptor)), "as-02 wav: fill the descriptor");
  MXF::InterchangeObject_list_t sub_descriptors;

  AS_02::PCM::MXFWriter writer;
  PCM::FrameBuffer frame(PCM::CalcFrameBufferSize(desc));
  check(ASDCP_SUCCESS(writer.OpenWrite(out, smpte_info(), essence_descriptor, sub_descriptors, EditRate_24)),
	"as-02 wav: open the MXF writer");
  while ( ASDCP_SUCCESS(parser.ReadFrame(frame)) )
    check(ASDCP_SUCCESS(writer.WriteFrame(frame)), "as-02 wav: write a frame");
  check(ASDCP_SUCCESS(writer.Finalize()), "as-02 wav: finalize");

  std::vector<ui8_t> mxf;
  std::vector<MXFPacket> elements;
  check(gc_elements(out, 0x16, mxf, elements), "as-02 wav: the MXF file is a sequence of KLV packets");

  check(elements.size() == 1, "as-02 wav: one clip-wrapped sound element");
  // ST 382 Table 1: wave clip-wrapped element (02h)
  check(element_keys_ok(mxf, elements, 0x02), "as-02 wav: element key bytes 13-16 (ST 382 Table 1, clip)");
  // ST 382 6.5.5: 8-byte BER long form (87h) for clip wrapping
  check(element_lengths_ok(mxf, elements, 8), "as-02 wav: element length is 87h plus 7 bytes (ST 382 6.5.5)");
  // ST 382 6.5.6: the element value is the complete wave audio data
  check(element_values(mxf, elements) == fixture.data, "as-02 wav: element value is the complete wave data (ST 382 6.5.6)");
  remove(out.c_str());
}
#endif

int
main()
{
  check_wav_elements();
  check_mpeg_elements();
#ifdef TEST_AS_02
  check_as02_wav_clip();
#endif

  if ( s_failures )
    {
      fprintf(stderr, "%d check(s) failed\n", s_failures);
      return 1;
    }

  printf("fixture-mxf-test: all checks passed\n");
  return 0;
}
