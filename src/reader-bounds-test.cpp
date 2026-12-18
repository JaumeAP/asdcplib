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

  The cases check return values and written bytes. Overflows of the old code
  are only visible under AddressSanitizer or UBSan (build with -fsanitize=address,undefined).

  1. EKLV packet shorter than its fixed fields: rejected without reading past
     the packet (an ASan build shows the old over-read).
  2. EKLV packet whose PlaintextOffset is larger than its SourceLength: rejected.
     An HMAC file without integrity pack decrypted without the HMAC test passes
     the length check, as in upstream.
  3. OpenEXR stringvector attribute: int32 length, then the bytes, per string.
  4. AIFF SSND chunk whose offset points past the chunk: rejected.
  5. WAV fmt chunk cut short by the end of the buffer: rejected (an ASan build
     shows the old over-read).
     The same in an RF64 header.
  6. ACES header attribute whose size runs past the frame, a header with no
     attribute, and a channel list cut inside an entry: rejected (same).
  7. JPEG 2000 CAP marker announcing more than MaxCapabilities values, and an
     MXF JPEG 2000 sub-descriptor with more Ccap values than that: at most
     MaxCapabilities are written, and the descriptor is rejected by the AS-DCP
     reader (an ASan build shows the old writes past Ccap). J2KProfile and
     QuantizationDefault values longer than the picture descriptor's fields:
     rejected. CodingStyleDefault is cut to its first 42 bytes (logged when longer).
     A serialized J2KExtendedCapabilities over MaxCapabilities parses.
  8. Integrity pack whose BER lengths push the HMAC past the frame: rejected.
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
read_eklv(const std::vector<byte_t>& value, ui32_t packet_length, FrameBuffer& CtFrameBuf,
	  AESDecContext* Ctx = 0, bool uses_hmac = false)
{
  const Dictionary& Dict = DefaultSMPTEDict();
  WriterInfo Info;
  Info.EncryptedEssence = true;
  Info.UsesHMAC = uses_hmac;
  memset(Info.ContextID, 0x11, UUIDlen);

  std::vector<byte_t> file(Dict.ul(MDD_CryptEssence), Dict.ul(MDD_CryptEssence) + SMPTE_UL_LENGTH);
  put_ber(file, packet_length);
  file.insert(file.end(), value.begin(), value.begin() + packet_length);

  MemReader reader(file);
  Kumu::fpos_t last_position = 0;
  FrameBuffer FrameBuf;
  FrameBuf.Capacity(1024);
  return Read_EKLV_Packet(reader, Dict, Info, last_position, CtFrameBuf, 0, 1, FrameBuf,
			  Dict.ul(MDD_WAVEssence), Ctx, 0);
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

#ifdef HAVE_OPENSSL
  // HMAC file, no integrity pack, decrypted without the HMAC test: upstream decrypts it, so the
  // length check passes (the made-up ESV then fails its check value, not the length)
  byte_t key[KeyLen];
  memset(key, 0x55, KeyLen);
  AESDecContext ctx;
  ctx.InitKey(key);
  FrameBuffer ct3;
  check(read_eklv(good, (ui32_t)good.size(), ct3, &ctx, true) == RESULT_CHECKFAIL,
	"EKLV: decrypting without the HMAC test does not need the integrity pack");
#endif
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

  // the same cut-off fmt chunk in an RF64 header of exactly SIMPLE_RF64_HEADER_LEN bytes
  std::vector<byte_t> r;
  put_fcc(r, "RF64"); put_le32(r, 0xffffffff); put_fcc(r, "WAVE");
  put_fcc(r, "ds64"); put_le32(r, 28);
  r.insert(r.end(), 28, 0);              // RIFF size, data size, sample count, table length
  put_fcc(r, "JUNK"); put_le32(r, 12); r.insert(r.end(), 12, 0);
  put_fcc(r, "fmt "); put_le32(r, 16);
  r.push_back(1); r.push_back(0);        // PCM
  r.push_back(2); r.push_back(0);        // channels
  r.push_back(0x80); r.push_back(0xbb);  // the buffer ends inside the sample rate

  byte_t* rbuf = new byte_t[r.size()];
  memcpy(rbuf, &r[0], r.size());
  RF64::SimpleRF64Header rheader;
  check(ASDCP_FAILURE(rheader.ReadFromBuffer(rbuf, (ui32_t)r.size(), &data_start)), "RF64: short fmt chunk is rejected");
  delete [] rbuf;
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

  // a header with no attribute: only the end-of-header byte
  std::vector<byte_t> e(AS_02::ACES::Magic, AS_02::ACES::Magic + 4);
  e.insert(e.end(), AS_02::ACES::Version_short, AS_02::ACES::Version_short + 4);
  e.push_back(0);
  AS_02::ACES::FrameBuffer efb;
  efb.Capacity((ui32_t)e.size());
  memcpy(efb.Data(), &e[0], e.size());
  efb.Size((ui32_t)e.size());
  check(ASDCP_FAILURE(AS_02::ACES::ParseMetadataIntoDesc(efb, desc)), "ACES: header with no attribute is rejected");

  // a channel list whose entry stops after 8 of its 16 bytes
  std::vector<byte_t> c(AS_02::ACES::Magic, AS_02::ACES::Magic + 4);
  c.insert(c.end(), AS_02::ACES::Version_short, AS_02::ACES::Version_short + 4);
  c.insert(c.end(), name, name + sizeof(name));
  c.insert(c.end(), type, type + sizeof(type));
  put_le32(c, 10);
  c.push_back('R'); c.push_back(0);
  c.insert(c.end(), 8, 0);
  c.push_back(0);                        // end of header
  AS_02::ACES::FrameBuffer cfb;
  cfb.Capacity((ui32_t)c.size());
  memcpy(cfb.Data(), &c[0], c.size());
  cfb.Size((ui32_t)c.size());
  AS_02::ACES::PictureDescriptor cdesc;
  check(ASDCP_FAILURE(AS_02::ACES::ParseMetadataIntoDesc(cfb, cdesc)), "ACES: short channel list is rejected");
}

static void
put16(std::vector<byte_t>& v, ui32_t x)
{
  v.push_back((byte_t)(x >> 8));
  v.push_back((byte_t)x);
}

static void
put32(std::vector<byte_t>& v, ui32_t x)
{
  put16(v, x >> 16);
  put16(v, x & 0xffff);
}

// A codestream main header: SOC, SIZ (three components, DataSize 45), COD with cod_data bytes of 0x22,
// QCD with three data bytes, the extra segments, SOD.
static std::vector<byte_t>
j2k_frame(ui32_t cod_data, const std::vector<byte_t>& extra = std::vector<byte_t>())
{
  std::vector<byte_t> v;
  v.push_back(0xff); v.push_back(0x4f);                  // SOC
  v.push_back(0xff); v.push_back(0x51);                  // SIZ: Lsiz 47 = 38 + 3 components
  put16(v, 47);
  put16(v, 0);                                           // Rsiz
  put32(v, 64); put32(v, 64);                            // Xsiz, Ysiz
  put32(v, 0); put32(v, 0);                              // XOsiz, YOsiz
  put32(v, 64); put32(v, 64);                            // XTsiz, YTsiz
  put32(v, 0); put32(v, 0);                              // XTOsiz, YTOsiz
  put16(v, 3);                                           // Csiz
  for ( int c = 0; c < 3; c++ )
    { v.push_back(0x07); v.push_back(0x01); v.push_back(0x01); }
  v.push_back(0xff); v.push_back(0x52);                  // COD
  put16(v, cod_data + 2);
  v.insert(v.end(), cod_data, 0x22);
  v.push_back(0xff); v.push_back(0x5c);                  // QCD: Lqcd 5 = 2 + 3 data bytes
  put16(v, 5);
  v.push_back(0x00); v.push_back(0x00); v.push_back(0x00);
  v.insert(v.end(), extra.begin(), extra.end());
  v.push_back(0xff); v.push_back(0x93);                  // SOD
  return v;
}

// Runs ParseMetadataIntoDesc on the bytes of a codestream frame.
static Result_t
j2k_parse(const std::vector<byte_t>& v, JP2K::PictureDescriptor& desc)
{
  JP2K::FrameBuffer fb;
  fb.Capacity((ui32_t)v.size());
  memcpy(fb.Data(), &v[0], v.size());
  fb.Size((ui32_t)v.size());
  return JP2K::ParseMetadataIntoDesc(fb, desc);
}

static void
test_j2k_cod()
{
  JP2K::PictureDescriptor* desc = 0;

  // a 42-byte COD is accepted and kept whole
  std::vector<byte_t> f = j2k_frame(42);
  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(f, *desc) == RESULT_OK, "J2K COD: 42-byte COD is accepted");
  std::vector<byte_t> want(42, 0x22);
  check(memcmp(&desc->CodingStyleDefault, &want[0], sizeof(JP2K::CodingStyleDefault_t)) == 0,
	"J2K COD: 42-byte COD is kept whole");
  delete desc;

  // 43 data bytes: rejected, the codestream path does not cut it
  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(j2k_frame(43), *desc) == RESULT_RAW_FORMAT, "J2K COD: 43-byte COD is rejected");
  delete desc;

  // 5 data bytes: below Scod + SGcod + SPcod
  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(j2k_frame(5), *desc) == RESULT_RAW_FORMAT, "J2K COD: 5-byte COD is rejected");
  delete desc;

  // Lcod 48 with 4 bytes present: the marker reader stops at the frame end
  std::vector<byte_t> o;
  o.push_back(0xff); o.push_back(0x4f);
  o.push_back(0xff); o.push_back(0x52);
  put16(o, 48);
  o.insert(o.end(), 4, 0x22);
  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(o, *desc) == RESULT_RAW_FORMAT, "J2K COD: Lcod past the frame end is rejected");
  delete desc;

  // Lcod 0: the length wraps, rejected
  std::vector<byte_t> z;
  z.push_back(0xff); z.push_back(0x4f);
  z.push_back(0xff); z.push_back(0x52);
  put16(z, 0);
  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(z, *desc) == RESULT_RAW_FORMAT, "J2K COD: Lcod 0 is rejected");
  delete desc;

  // a truncated marker (one byte after SOC) is a raw essence error, not a format error
  std::vector<byte_t> t;
  t.push_back(0xff); t.push_back(0x4f);
  t.push_back(0xff);
  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(t, *desc) == RESULT_RAW_ESS, "J2K COD: truncated marker is rejected as raw essence");
  delete desc;

  // a tile-part COD (0x33) after SOT does not replace the main-header COD (0x22)
  std::vector<byte_t> tile;
  tile.push_back(0xff); tile.push_back(0x90);            // SOT
  put16(tile, 10);
  put16(tile, 0);                                        // Isot
  put32(tile, 0);                                        // Psot
  tile.push_back(0); tile.push_back(1);                  // TPsot, TNsot
  tile.push_back(0xff); tile.push_back(0x52);            // COD of the tile
  put16(tile, 12);
  tile.insert(tile.end(), 10, 0x33);
  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(j2k_frame(10, tile), *desc) == RESULT_OK, "J2K tile: tile-part header parses");
  check(desc->CodingStyleDefault.Scod == 0x22, "J2K tile: the main-header COD is kept, not the tile COD");
  delete desc;

  // a short tile-part COD (Lcod 2) is refused as a short main-header COD would be
  std::vector<byte_t> short_tile;
  short_tile.push_back(0xff); short_tile.push_back(0x90);
  put16(short_tile, 10);
  put16(short_tile, 0);
  put32(short_tile, 0);
  short_tile.push_back(0); short_tile.push_back(1);
  short_tile.push_back(0xff); short_tile.push_back(0x52);
  put16(short_tile, 2);
  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(j2k_frame(10, short_tile), *desc) == RESULT_RAW_FORMAT, "J2K tile: a short tile COD is rejected");
  delete desc;

  // tile-part segments: the size check applies before the tile skip (COD Lcod 11 has 9 data bytes, below 10)
  auto tile_with = [](byte_t marker, ui16_t lseg, const std::vector<byte_t>& body) {
    std::vector<byte_t> t;
    t.push_back(0xff); t.push_back(0x90);
    put16(t, 10);
    put16(t, 0);
    put32(t, 0);
    t.push_back(0); t.push_back(1);
    t.push_back(0xff); t.push_back(marker);
    put16(t, lseg);
    t.insert(t.end(), body.begin(), body.end());
    return t;
  };

  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(j2k_frame(10, tile_with(0x52, 11, std::vector<byte_t>(9, 0x33))), *desc) == RESULT_RAW_FORMAT,
	"J2K tile: a tile COD with 9 data bytes is rejected");
  delete desc;

  // a tile QCD with one data byte is refused; a two-byte one (NL=0) is size-legal and ignored
  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(j2k_frame(10, tile_with(0x5c, 3, std::vector<byte_t>(1, 0x40))), *desc) == RESULT_RAW_FORMAT,
	"J2K tile: a tile QCD with one data byte is rejected");
  delete desc;

  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(j2k_frame(10, tile_with(0x5c, 4, std::vector<byte_t>(2, 0x40))), *desc) == RESULT_OK,
	"J2K tile: a tile QCD with two data bytes (NL=0) parses");
  delete desc;

  // a codestream with a COD and no SIZ fails instead of returning zeros
  std::vector<byte_t> n;
  n.push_back(0xff); n.push_back(0x4f);
  n.push_back(0xff); n.push_back(0x52);
  put16(n, 12);
  n.insert(n.end(), 10, 0x22);
  n.push_back(0xff); n.push_back(0x93);
  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(n, *desc) == RESULT_RAW_FORMAT, "J2K main header: no SIZ, COD or QCD is rejected");
  delete desc;
}

static void
test_j2k_cap_parse()
{
  JP2K::PictureDescriptor* desc = 0;

  // three 16-bit Ccap values after a 4-byte Pcap, in order
  std::vector<byte_t> cap;
  cap.push_back(0xff); cap.push_back(0x50);
  put16(cap, 12);
  put32(cap, 0x00000007);
  put16(cap, 0x1111); put16(cap, 0x2222); put16(cap, 0x3333);
  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(j2k_frame(10, cap), *desc) == RESULT_OK, "J2K CAP: parse succeeds");
  check(desc->ExtendedCapabilities.N == 3, "J2K CAP: three values kept");
  check(desc->ExtendedCapabilities.Ccap[0] == 0x1111 && desc->ExtendedCapabilities.Ccap[1] == 0x2222
	&& desc->ExtendedCapabilities.Ccap[2] == 0x3333, "J2K CAP: Ccap values are the 16-bit fields in order");
  delete desc;

  // Lcap 2: no room for Pcap, rejected before the accessor reads it
  std::vector<byte_t> short_cap;
  short_cap.push_back(0xff); short_cap.push_back(0x50);
  put16(short_cap, 2);
  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(j2k_frame(10, short_cap), *desc) == RESULT_RAW_FORMAT, "J2K CAP: Lcap 2 is rejected");
  delete desc;

  // 128 Ccap values: more than MaxCapabilities, rejected instead of truncated to a negative count
  std::vector<byte_t> big_cap;
  big_cap.push_back(0xff); big_cap.push_back(0x50);
  put16(big_cap, 2 + 4 + 256);
  put32(big_cap, 0);
  big_cap.insert(big_cap.end(), 256, 0x01);
  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(j2k_frame(10, big_cap), *desc) == RESULT_RAW_FORMAT, "J2K CAP: 128 values are rejected");
  delete desc;

  // SIZ of 36 data bytes: shorter than the 45 that three components need
  std::vector<byte_t> siz;
  siz.push_back(0xff); siz.push_back(0x51);
  put16(siz, 38);
  siz.insert(siz.end(), 36, 0x00);
  desc = new JP2K::PictureDescriptor;
  check(j2k_parse(siz, *desc) == RESULT_RAW_FORMAT, "J2K SIZ: short SIZ is rejected");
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

  // more J2KProfile values than Pprf[MaxPRFN] holds
  MXF::JPEG2000PictureSubDescriptor prf(dict);
  for ( int i = 0; i < JP2K::MaxPRFN + 1; ++i )
    prf.J2KProfile.get().push_back(Kumu::ArchivableUi16(1));
  prf.J2KProfile.set_has_value(true);
  check(MD_to_JP2K_PDesc(essence, prf, ASDCP::Rational(24, 1), ASDCP::Rational(24, 1), *pdesc) == RESULT_FORMAT,
	"J2K descriptor: more than MaxPRFN J2KProfile values is rejected");

  // CodingStyleDefault: the struct holds 42 bytes; 43 (legal, NL=32) and 44 are cut to 42
  // without overflow (ASan), and the first 42 bytes are kept
  MXF::JPEG2000PictureSubDescriptor csd(dict);
  csd.CodingStyleDefault.get().Capacity(44);
  csd.CodingStyleDefault.get().Set(std::vector<byte_t>(43, 0x22).data(), 43);
  csd.CodingStyleDefault.set_has_value(true);
  csd.QuantizationDefault.get().Set(std::vector<byte_t>(2, 0x40).data(), 2);  // NL=0: Sqcd plus one SPqcd byte
  csd.QuantizationDefault.set_has_value(true);
  csd.QuantizationDefault.get().Set(std::vector<byte_t>(1, 0x40).data(), 1);
  check(MD_to_JP2K_PDesc(essence, csd, ASDCP::Rational(24, 1), ASDCP::Rational(24, 1), *pdesc) == RESULT_FORMAT,
	"J2K descriptor: a 1-byte QuantizationDefault is rejected");
  csd.QuantizationDefault.get().Set(std::vector<byte_t>(2, 0x40).data(), 2);
  check(MD_to_JP2K_PDesc(essence, csd, ASDCP::Rational(24, 1), ASDCP::Rational(24, 1), *pdesc) == RESULT_OK
	&& ((const byte_t*)&pdesc->CodingStyleDefault)[41] == 0x22,
	"J2K descriptor: a 43-byte CodingStyleDefault is accepted and its first 42 bytes kept");
  csd.CodingStyleDefault.get().Set(std::vector<byte_t>(44, 0x22).data(), 44);
  check(MD_to_JP2K_PDesc(essence, csd, ASDCP::Rational(24, 1), ASDCP::Rational(24, 1), *pdesc) == RESULT_OK,
	"J2K descriptor: a 44-byte CodingStyleDefault is accepted without overflow");

  // QuantizationDefault: Sqcd plus up to MaxDefaults SPqcd bytes; SPqcdLength is a ui8_t
  MXF::JPEG2000PictureSubDescriptor qcd(dict);
  qcd.QuantizationDefault.get().Capacity(2 + JP2K::MaxDefaults);
  qcd.QuantizationDefault.get().Set(std::vector<byte_t>(JP2K::MaxDefaults, 0x22).data(), JP2K::MaxDefaults);
  qcd.QuantizationDefault.set_has_value(true);
  check(MD_to_JP2K_PDesc(essence, qcd, ASDCP::Rational(24, 1), ASDCP::Rational(24, 1), *pdesc) == RESULT_OK
	&& pdesc->QuantizationDefault.SPqcdLength == JP2K::MaxDefaults - 1,
	"J2K descriptor: a QuantizationDefault of MaxDefaults bytes is accepted with its length kept");
  qcd.QuantizationDefault.get().Set(std::vector<byte_t>(JP2K::MaxDefaults + 1, 0x22).data(), JP2K::MaxDefaults + 1);
  check(MD_to_JP2K_PDesc(essence, qcd, ASDCP::Rational(24, 1), ASDCP::Rational(24, 1), *pdesc) == RESULT_FORMAT,
	"J2K descriptor: QuantizationDefault one byte longer than MaxDefaults is rejected");
  // an absent QuantizationDefault is accepted with a zeroed value; the writer refuses that value
  MXF::JPEG2000PictureSubDescriptor no_qcd(dict);
  check(MD_to_JP2K_PDesc(essence, no_qcd, ASDCP::Rational(24, 1), ASDCP::Rational(24, 1), *pdesc) == RESULT_OK
	&& pdesc->QuantizationDefault.SPqcdLength == 0,
	"J2K descriptor: an absent QuantizationDefault is accepted and zeroed");
  MXF::CDCIEssenceDescriptor out_essence(dict);
  MXF::JPEG2000PictureSubDescriptor out_sub(dict);
  check(JP2K_PDesc_to_MD(*pdesc, *dict, out_essence, out_sub) == RESULT_FORMAT,
	"J2K descriptor: the writer refuses a QuantizationDefault with no SPqcd byte");
  delete pdesc;

  // a serialized J2KExtendedCapabilities with more Ccap values than EncodeString writes
  MXF::J2KExtendedCapabilitiesType caps;
  caps.Pcap = 0x00020000;                // EncodeString writes nothing unless Pcap is set
  for ( int i = 0; i < 40; ++i )
    caps.Ccap.push_back(Kumu::ArchivableUi16(ui16_t(i + 1)));
  byte_t buf[256];
  Kumu::MemIOWriter writer(buf, sizeof(buf));
  check(caps.Archive(&writer), "J2K capabilities: archived");
  Kumu::MemIOReader reader(buf, writer.Length());
  MXF::J2KExtendedCapabilitiesType read_caps;
  // wire format: Pcap, then the count (40) and the item size (2), then the values
  const byte_t wire_head[12] = { 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x02 };
  check(memcmp(buf, wire_head, sizeof(wire_head)) == 0, "J2K capabilities: archived header bytes");
  check(read_caps.Unarchive(&reader) && read_caps.Pcap == 0x00020000 && read_caps.Ccap.size() == 40,
	"J2K capabilities: round trip keeps Pcap and the count");
  // the count is asserted above; this loop only compares the values it finds
  bool values_ok = true;
  for ( size_t i = 0; values_ok && i < read_caps.Ccap.size(); ++i )
    values_ok = read_caps.Ccap[i].value == ui16_t(i + 1);
  check(values_ok, "J2K capabilities: round trip keeps every value in order");
  char caps_str[128];
  caps.EncodeString(caps_str, sizeof(caps_str)); // 32 two-digit hex entries fit in the 96-byte string
  check(strlen(caps_str) == 95, "J2K capabilities: EncodeString writes at most MaxCapabilities values");
}

#ifdef HAVE_OPENSSL
static void
test_intpack()
{
  // integrity pack whose 9-byte BER lengths push the HMAC past the end of the frame
  std::vector<byte_t> v;
  v.push_back(0x88); put_be64(v, UUIDlen);
  v.insert(v.end(), UUIDlen, 0x33);          // AssetID
  v.push_back(0x88); put_be64(v, 8);
  put_be64(v, 7);                            // sequence
  v.push_back(0x88); put_be64(v, HMAC_SIZE);
  v.resize(klv_intpack_size, 0x44);

  FrameBuffer fb;
  fb.Capacity((ui32_t)v.size());
  memcpy(fb.Data(), &v[0], v.size());
  fb.Size((ui32_t)v.size());

  byte_t key[KeyLen], asset_id[UUIDlen];
  memset(key, 0x55, KeyLen);
  memset(asset_id, 0x33, UUIDlen);
  HMACContext hmac;
  hmac.InitKey(key, LS_MXF_SMPTE);
  IntegrityPack pack;
  check(pack.TestValues(fb, asset_id, 7, &hmac) == RESULT_HMACFAIL, "Integrity pack: HMAC past the frame is rejected");
}
#endif

// with an argument (eklv, stringvector, aiff, wav, aces, j2kdesc, intpack, j2kcod, j2kcapparse) runs only that test
int
main(int argc, const char** argv)
{
  const char* only = argc > 1 ? argv[1] : 0;
  if ( ! only || strcmp(only, "eklv") == 0 ) test_eklv();
  if ( ! only || strcmp(only, "stringvector") == 0 ) test_stringvector();
  if ( ! only || strcmp(only, "aiff") == 0 ) test_aiff();
  if ( ! only || strcmp(only, "wav") == 0 ) test_wav();
  if ( ! only || strcmp(only, "aces") == 0 ) test_aces();
  if ( ! only || strcmp(only, "j2kdesc") == 0 ) test_j2k_desc();
  if ( ! only || strcmp(only, "j2kcod") == 0 ) test_j2k_cod();
  if ( ! only || strcmp(only, "j2kcapparse") == 0 ) test_j2k_cap_parse();
#ifdef HAVE_OPENSSL
  if ( ! only || strcmp(only, "intpack") == 0 ) test_intpack();
#endif

  if ( s_failures )
    {
      fprintf(stderr, "%d check(s) failed\n", s_failures);
      return 1;
    }

  printf("reader-bounds-test: all checks passed\n");
  return 0;
}
