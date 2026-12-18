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

/*! \file    klv-ber-test.cpp
    \brief   Checks the BER length decoder against ST 377-1 6.3.4 and ST 336.

  A length below 128 is one byte holding the value (short form); otherwise the first byte
  is 80h plus the number of length bytes that follow, most significant byte first. A decoder
  accepts both forms. The expected values are written out by hand from that rule.
*/

#include "KLV.h"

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

static void
read_case(const char* what, const byte_t* ber, ui32_t expected_size, ui64_t expected_value)
{
  ui64_t val = 0;
  char msg[120];

  snprintf(msg, sizeof(msg), "%s: read_BER succeeds", what);
  check(Kumu::read_BER(ber, &val), msg);
  snprintf(msg, sizeof(msg), "%s: value", what);
  check(val == expected_value, msg);
  snprintf(msg, sizeof(msg), "%s: BER_length", what);
  check(Kumu::BER_length(ber) == expected_size, msg);

  const byte_t* p = ber;
  snprintf(msg, sizeof(msg), "%s: read_test_BER", what);
  check(Kumu::read_test_BER(const_cast<byte_t**>(&p), expected_value), msg);
  snprintf(msg, sizeof(msg), "%s: read_test_BER advances by the BER length", what);
  check(p == ber + expected_size, msg);
}

int
main(int, const char**)
{
  const byte_t short_zero[] = { 0x00 };
  const byte_t short_five[] = { 0x05 };
  const byte_t short_max[] = { 0x7f };
  const byte_t long_one[] = { 0x81, 0x80 };
  const byte_t long_two[] = { 0x82, 0x01, 0x00 };
  const byte_t long_four[] = { 0x84, 0x00, 0x00, 0x01, 0x2c };

  read_case("short form 0", short_zero, 1, 0);
  read_case("short form 5", short_five, 1, 5);
  read_case("short form 127", short_max, 1, 127);
  read_case("long form 1 byte", long_one, 2, 128);
  read_case("long form 2 bytes", long_two, 3, 256);
  read_case("long form 4 bytes", long_four, 5, 300);

  // a KLV packet with a short-form length: 16 byte key, length 3, three value bytes
  byte_t packet[SMPTE_UL_LENGTH + 1 + 3];
  memset(packet, 0, sizeof(packet));
  memcpy(packet, SMPTE_UL_START, 4);
  packet[SMPTE_UL_LENGTH] = 0x03;
  packet[SMPTE_UL_LENGTH + 1] = 0x11;
  packet[SMPTE_UL_LENGTH + 2] = 0x22;
  packet[SMPTE_UL_LENGTH + 3] = 0x33;

  KLVPacket klv;
  Result_t result = klv.InitFromBuffer(packet, sizeof(packet));
  check(ASDCP_SUCCESS(result), "KLV packet with a short-form length is accepted");
  check(klv.ValueLength() == 3, "KLV packet value length is 3");
  check(klv.KLLength() == SMPTE_UL_LENGTH + 1, "KLV packet key and length take 17 bytes");

  // what is not a length stays rejected: 89h announces 9 length bytes, more than 8 allowed
  ui64_t val = 0;
  const byte_t too_long[] = { 0x89, 0, 0, 0, 0, 0, 0, 0, 0, 1 };
  check(! Kumu::read_BER(too_long, &val), "a BER length of more than 8 bytes is rejected");
  const byte_t not_a_length[] = { 0x90 };
  check(Kumu::BER_length(not_a_length) == 0, "BER_length of 90h is 0");

  if ( s_failures == 0 )
    printf("klv-ber-test: all checks passed\n");

  return s_failures == 0 ? 0 : 1;
}
