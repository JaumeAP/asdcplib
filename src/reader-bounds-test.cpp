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

/*! \file    reader-bounds-test.cpp
    \version $Id$
    \brief   Readers stay inside the bytes they were given.

  1. EKLV packet shorter than its fixed fields: rejected without reading past
     the packet (an ASan build shows the old over-read).
  2. EKLV packet whose PlaintextOffset is larger than its SourceLength: rejected.
  3. OpenEXR stringvector attribute: int32 length, then the bytes, per string.
  4. AIFF SSND chunk whose offset points past the chunk: rejected.
  5. WAV fmt chunk cut short by the end of the buffer: rejected (an ASan build
     shows the old over-read).
  6. ACES header attribute whose size runs past the frame: rejected (same).
  7. JPEG 2000 CAP marker announcing more than MaxCapabilities values, and an
     MXF JPEG 2000 sub-descriptor with more Ccap values than that: at most
     MaxCapabilities are kept, or the descriptor is rejected (an ASan build
     shows the old writes past Ccap).
*/

#include "AS_DCP_internal.h"
#include "Wav.h"
#include "ACES.h"
#include <AS_02_ACES.h>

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

// in-memory Kumu::IFileReader
class MemReader : public Kumu::IFileReader
{
  const std::vector<byte_t>& m_Data;
  mutable size_t m_Pos;

public:
  MemReader(const std::vector<byte_t>& data) : m_Data(data), m_Pos(0) {}
  Result_t OpenRead(const std::string&) const { return RESULT_OK; }
  Result_t Close() const { return RESULT_OK; }
  int64_t Size() const { return m_Data.size(); }
  Result_t Seek(Kumu::fpos_t pos, Kumu::SeekPos_t) const { m_Pos = (size_t)pos; return RESULT_OK; }
  Result_t Tell(Kumu::fpos_t* pos) const { *pos = m_Pos; return RESULT_OK; }
  bool IsOpen() const { return true; }

  Result_t Read(byte_t* buf, ui32_t len, ui32_t* read_count) const
  {
    size_t n = m_Pos < m_Data.size() ? m_Data.size() - m_Pos : 0;
    if ( n > len ) n = len;
    if ( n ) memcpy(buf, &m_Data[m_Pos], n);
    m_Pos += n;
    if ( read_count ) *read_count = (ui32_t)n;
    return n ? RESULT_OK : RESULT_ENDOFFILE;
  }
};

static void
put_ber(std::vector<byte_t>& v, ui32_t len)
{
  v.push_back(0x83);
  v.push_back((len >> 16) & 0xff);
  v.push_back((len >> 8) & 0xff);
  v.push_back(len & 0xff);
}

static void
put_be64(std::vector<byte_t>& v, ui64_t x)
{
  for ( int i = 7; i >= 0; --i )
    v.push_back((x >> (8 * i)) & 0xff);
}

// value of an EKLV packet with no integrity pack
static std::vector<byte_t>
eklv_value(const byte_t* context_id, const byte_t* essence_ul, ui32_t plaintext_offset, ui32_t source_length)
{
  std::vector<byte_t> v;
  put_ber(v, UUIDlen);
  v.insert(v.end(), context_id, context_id + UUIDlen);
  put_ber(v, 8);
  put_be64(v, plaintext_offset);
  put_ber(v, SMPTE_UL_LENGTH);
  v.insert(v.end(), essence_ul, essence_ul + SMPTE_UL_LENGTH);
  put_ber(v, 8);
  put_be64(v, source_length);
  ui32_t esv_length = calc_esv_length(source_length, plaintext_offset);
  put_ber(v, esv_length);
  v.insert(v.end(), esv_length, 0x5a);
  return v;
}

static Result_t
read_eklv(const std::vector<byte_t>& value, ui32_t packet_length, FrameBuffer& CtFrameBuf)
{
  const Dictionary& Dict = DefaultSMPTEDict();
  WriterInfo Info;
  Info.EncryptedEssence = true;
  memset(Info.ContextID, 0x11, UUIDlen);

  std::vector<byte_t> file(Dict.ul(MDD_CryptEssence), Dict.ul(MDD_CryptEssence) + SMPTE_UL_LENGTH);
  put_ber(file, packet_length);
  file.insert(file.end(), value.begin(), value.begin() + packet_length);

  MemReader reader(file);
  Kumu::fpos_t last_position = 0;
  FrameBuffer FrameBuf;
  FrameBuf.Capacity(1024);
  return Read_EKLV_Packet(reader, Dict, Info, last_position, CtFrameBuf, 0, 1, FrameBuf,
			  Dict.ul(MDD_WAVEssence), 0, 0);
}

static void
test_eklv()
{
  const Dictionary& Dict = DefaultSMPTEDict();
  byte_t context_id[UUIDlen];
  memset(context_id, 0x11, UUIDlen);

  // the valid packet is read whole
  std::vector<byte_t> good = eklv_value(context_id, Dict.ul(MDD_WAVEssence), 0, 16);
  FrameBuffer ct;
  check(ASDCP_SUCCESS(read_eklv(good, (ui32_t)good.size(), ct)), "EKLV: valid packet is read");

  // a 2-byte packet: its buffer is 2 bytes, so reading the fields over-reads it
  FrameBuffer small;
  check(read_eklv(good, 2, small) == RESULT_FORMAT, "EKLV: packet shorter than its fields is rejected");

  // PlaintextOffset 32 > SourceLength 16 (the ESV length still matches the old wrapped computation)
  std::vector<byte_t> bad = eklv_value(context_id, Dict.ul(MDD_WAVEssence), 32, 16);
  FrameBuffer ct2;
  check(read_eklv(bad, (ui32_t)bad.size(), ct2) == RESULT_FORMAT, "EKLV: PlaintextOffset > SourceLength is rejected");
}

static void
test_stringvector()
{
  const byte_t buf[] = { 2, 0, 0, 0, 'a', 'b', 3, 0, 0, 0, 'c', 'd', 'e' };
  AS_02::ACES::stringVector value;
  AS_02::ACES::ACESDataAccessor::AsStringVector(buf, sizeof(buf), value);
  check(value.size() == 2 && value[0] == "ab" && value[1] == "cde", "stringvector: two strings");

  const byte_t bad[] = { 0x10, 0, 0, 0, 'a', 'b' }; // length past the end
  AS_02::ACES::stringVector none;
  AS_02::ACES::ACESDataAccessor::AsStringVector(bad, sizeof(bad), none);
  check(none.empty(), "stringvector: length past the end gives nothing");
}

static void
put_fcc(std::vector<byte_t>& v, const char* fcc)
{
  v.insert(v.end(), fcc, fcc + 4);
}

static void
put_be32(std::vector<byte_t>& v, ui32_t x)
{
  for ( int i = 3; i >= 0; --i )
    v.push_back((x >> (8 * i)) & 0xff);
}

static void
put_le32(std::vector<byte_t>& v, ui32_t x)
{
  for ( int i = 0; i < 4; ++i )
    v.push_back((x >> (8 * i)) & 0xff);
}

static void
test_aiff()
{
  std::vector<byte_t> v;
  put_fcc(v, "FORM"); put_be32(v, 4 + 26 + 20); put_fcc(v, "AIFF");
  put_fcc(v, "COMM"); put_be32(v, 18);
  v.push_back(0); v.push_back(2);        // channels
  put_be32(v, 1);                        // sample frames
  v.push_back(0); v.push_back(16);       // sample size
  static const byte_t rate[10] = { 0x40, 0x0e, 0xbb, 0x80, 0, 0, 0, 0, 0, 0 }; // 48000
  v.insert(v.end(), rate, rate + 10);
  put_fcc(v, "SSND"); put_be32(v, 12);
  put_be32(v, 100);                      // offset past the chunk
  put_be32(v, 0);                        // block size
  put_be32(v, 0);                        // one frame of samples

  AIFF::SimpleAIFFHeader header;
  ui32_t data_start = 0;
  check(header.ReadFromBuffer(&v[0], (ui32_t)v.size(), &data_start) == RESULT_RAW_FORMAT,
	"AIFF: SSND offset past the chunk is rejected");
}

static void
test_wav()
{
  std::vector<byte_t> v;
  put_fcc(v, "RIFF"); put_le32(v, 4 + 20 + 8 + 16); put_fcc(v, "WAVE");
  put_fcc(v, "JUNK"); put_le32(v, 12); v.insert(v.end(), 12, 0); // reaches the 46-byte minimum
  put_fcc(v, "fmt "); put_le32(v, 16);
  v.push_back(1); v.push_back(0);        // PCM
  v.push_back(2); v.push_back(0);        // channels
  v.push_back(0x80); v.push_back(0xbb);  // the buffer ends inside the sample rate

  // exact-size heap copy, so an over-read leaves the allocation
  byte_t* buf = new byte_t[v.size()];
  memcpy(buf, &v[0], v.size());
  Wav::SimpleWaveHeader header;
  ui32_t data_start = 0;
  check(ASDCP_FAILURE(header.ReadFromBuffer(buf, (ui32_t)v.size(), &data_start)), "WAV: short fmt chunk is rejected");
  delete [] buf;
}

static void
test_aces()
{
  std::vector<byte_t> v(AS_02::ACES::Magic, AS_02::ACES::Magic + 4);
  v.insert(v.end(), AS_02::ACES::Version_short, AS_02::ACES::Version_short + 4);
  const char name[] = "channels";
  const char type[] = "chlist";
  v.insert(v.end(), name, name + sizeof(name));
  v.insert(v.end(), type, type + sizeof(type));
  put_le32(v, 1000);                     // value size past the frame
  v.push_back('R');

  AS_02::ACES::FrameBuffer fb;
  fb.Capacity((ui32_t)v.size());
  memcpy(fb.Data(), &v[0], v.size());
  fb.Size((ui32_t)v.size());
  AS_02::ACES::PictureDescriptor desc;
  check(ASDCP_FAILURE(AS_02::ACES::ParseMetadataIntoDesc(fb, desc)), "ACES: attribute past the frame is rejected");
}

static void
test_j2k_cap()
{
  // SOC, a CAP marker announcing 100 Ccap values, SOD
  std::vector<byte_t> v;
  v.push_back(0xff); v.push_back(0x4f);
  v.push_back(0xff); v.push_back(0x50);
  v.push_back(0); v.push_back(206);      // Lcap: 2 + 4 (Pcap) + 200
  v.push_back(0x00); v.push_back(0x02); v.push_back(0x00); v.push_back(0x00); // Pcap
  v.insert(v.end(), 200, 0x11);
  v.push_back(0xff); v.push_back(0x93);

  JP2K::FrameBuffer fb;
  fb.Capacity((ui32_t)v.size());
  memcpy(fb.Data(), &v[0], v.size());
  fb.Size((ui32_t)v.size());

  // heap copy, so a write past Ccap[MaxCapabilities] leaves the allocation
  JP2K::PictureDescriptor* desc = new JP2K::PictureDescriptor;
  JP2K::ParseMetadataIntoDesc(fb, *desc);
  check(desc->ExtendedCapabilities.N <= JP2K::MaxCapabilities, "J2K CAP: at most MaxCapabilities values are kept");
  delete desc;
}

static void
test_j2k_desc()
{
  // an MXF descriptor carrying more Ccap values than the picture descriptor holds
  const Dictionary* dict = &DefaultSMPTEDict();
  MXF::CDCIEssenceDescriptor essence(dict);
  MXF::JPEG2000PictureSubDescriptor sub(dict);
  sub.J2KExtendedCapabilities.get().Pcap = 0x00020000;
  for ( int i = 0; i < 40; ++i )
    sub.J2KExtendedCapabilities.get().Ccap.push_back(Kumu::ArchivableUi16(1));
  sub.J2KExtendedCapabilities.set_has_value(true);

  JP2K::PictureDescriptor* pdesc = new JP2K::PictureDescriptor;
  check(MD_to_JP2K_PDesc(essence, sub, ASDCP::Rational(24, 1), ASDCP::Rational(24, 1), *pdesc) == RESULT_FORMAT,
	"J2K descriptor: more than MaxCapabilities Ccap values is rejected");
  delete pdesc;
}

// with an argument (eklv, stringvector, aiff, wav, aces, j2kcap, j2kdesc) runs only that test
int
main(int argc, const char** argv)
{
  const char* only = argc > 1 ? argv[1] : 0;
  if ( ! only || strcmp(only, "eklv") == 0 ) test_eklv();
  if ( ! only || strcmp(only, "stringvector") == 0 ) test_stringvector();
  if ( ! only || strcmp(only, "aiff") == 0 ) test_aiff();
  if ( ! only || strcmp(only, "wav") == 0 ) test_wav();
  if ( ! only || strcmp(only, "aces") == 0 ) test_aces();
  if ( ! only || strcmp(only, "j2kcap") == 0 ) test_j2k_cap();
  if ( ! only || strcmp(only, "j2kdesc") == 0 ) test_j2k_desc();

  if ( s_failures )
    {
      fprintf(stderr, "%d check(s) failed\n", s_failures);
      return 1;
    }

  printf("reader-bounds-test: all checks passed\n");
  return 0;
}
