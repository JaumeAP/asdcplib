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

/*! \file    aes-hmac-test.cpp
    \version $Id$
    \brief   Checks AESEncContext, AESDecContext and HMACContext against known values.

  AES: the CBC-AES128 vectors of NIST SP 800-38A, F.2.1 and F.2.2, encrypted in one call
  and in two calls (the IV must carry over), and decrypted in two calls, to a separate
  buffer (as AS_DCP_MXF.cpp does) and in place. FIPS 197 Appendix B: one AES-128 block.
  HMAC: MIC keys and HMAC-SHA1 values computed independently of asdcplib, for both the
  MXF Interop key (SHA-1 of key and nonce) and the SMPTE key (FIPS 186-2 generator).
  They were computed in Python: the MIC keys follow SMPTE 430-6 (Interop: the first 16
  bytes of SHA-1(key || nonce); SMPTE: x1 of the FIPS 186-2 generator, whose G function
  is the SHA-1 compression of one block), and the HMACs with hashlib and hmac.
*/

#include <AS_DCP.h>

#include <cstdio>
#include <cstring>

using namespace ASDCP;

static int s_failures = 0;

static void
check(bool ok, const char* what, const char* prefix = 0)
{
  if ( ! ok )
    {
      fprintf(stderr, "FAIL: %s%s%s\n", prefix ? prefix : "", prefix ? ": " : "", what);
      ++s_failures;
    }
}

static void
from_hex(const char* hex, byte_t* out, ui32_t len)
{
  for ( ui32_t i = 0; i < len; ++i )
    {
      unsigned int v = 0;
      sscanf(hex + 2 * i, "%2x", &v);
      out[i] = (byte_t)v;
    }
}

static void
test_aes()
{
  byte_t key[16], iv[16], pt[64], ct[64], buf[64], last_iv[16];
  from_hex("2b7e151628aed2a6abf7158809cf4f3c", key, 16);
  from_hex("000102030405060708090a0b0c0d0e0f", iv, 16);
  from_hex("6bc1bee22e409f96e93d7e117393172a" "ae2d8a571e03ac9c9eb76fac45af8e51"
	   "30c81c46a35ce411e5fbc1191a0a52ef" "f69f2445df4f9b17ad2b417be66c3710", pt, 64);
  from_hex("7649abac8119b246cee98e9b12e9197d" "5086cb9b507219ee95db113a917678b2"
	   "73bed6b8e3c1743b7116e69e22229516" "3ff1caa1681fac09120eca307586e1a7", ct, 64);

  AESEncContext enc;
  check(ASDCP_SUCCESS(enc.InitKey(key)) && ASDCP_SUCCESS(enc.SetIVec(iv)), "encrypt init");
  check(ASDCP_SUCCESS(enc.EncryptBlock(pt, buf, 64)), "encrypt one call");
  check(memcmp(buf, ct, 64) == 0, "encrypt one call: ciphertext");
  check(ASDCP_SUCCESS(enc.GetIVec(last_iv)) && memcmp(last_iv, ct + 48, 16) == 0,
	"encrypt: IV after the call is the last ciphertext block");

  memset(buf, 0, 64);
  check(ASDCP_SUCCESS(enc.SetIVec(iv)), "encrypt reset IV");
  check(ASDCP_SUCCESS(enc.EncryptBlock(pt, buf, 16)) && ASDCP_SUCCESS(enc.EncryptBlock(pt + 16, buf + 16, 48)),
	"encrypt two calls");
  check(memcmp(buf, ct, 64) == 0, "encrypt two calls: ciphertext");

  AESDecContext dec;
  memset(buf, 0, 64);
  check(ASDCP_SUCCESS(dec.InitKey(key)) && ASDCP_SUCCESS(dec.SetIVec(iv)), "decrypt init");
  check(ASDCP_SUCCESS(dec.DecryptBlock(ct, buf, 16)) && ASDCP_SUCCESS(dec.DecryptBlock(ct + 16, buf + 16, 48)),
	"decrypt two calls");
  check(memcmp(buf, pt, 64) == 0, "decrypt two calls: plaintext");

  memcpy(buf, ct, 64);
  check(ASDCP_SUCCESS(dec.SetIVec(iv)), "decrypt reset IV");
  check(ASDCP_SUCCESS(dec.DecryptBlock(buf, buf, 32)) && ASDCP_SUCCESS(dec.DecryptBlock(buf + 32, buf + 32, 32)),
	"decrypt in place, two calls");
  check(memcmp(buf, pt, 64) == 0, "decrypt in place, two calls: plaintext");
}

// FIPS 197 (update 1), Appendix B: one AES-128 block. CBC with a zero IV over one
// block is the bare cipher.
static void
test_fips197()
{
  byte_t key[16], iv[16], pt[16], ct[16], buf[16];
  from_hex("2b7e151628aed2a6abf7158809cf4f3c", key, 16);
  memset(iv, 0, 16);
  from_hex("3243f6a8885a308d313198a2e0370734", pt, 16);
  from_hex("3925841d02dc09fbdc118597196a0b32", ct, 16);

  AESEncContext enc;
  check(ASDCP_SUCCESS(enc.InitKey(key)) && ASDCP_SUCCESS(enc.SetIVec(iv))
	&& ASDCP_SUCCESS(enc.EncryptBlock(pt, buf, 16)), "FIPS 197 B: encrypt");
  check(memcmp(buf, ct, 16) == 0, "FIPS 197 B: ciphertext");

  AESDecContext dec;
  check(ASDCP_SUCCESS(dec.InitKey(key)) && ASDCP_SUCCESS(dec.SetIVec(iv))
	&& ASDCP_SUCCESS(dec.DecryptBlock(ct, buf, 16)), "FIPS 197 B: decrypt");
  check(memcmp(buf, pt, 16) == 0, "FIPS 197 B: plaintext");
}

static void
test_hmac(LabelSet_t set_type, const char* name, const char* mic_hex, const char* hmac_hex)
{
  static const char msg[] = "The quick brown fox jumps over the lazy dog";
  const ui32_t msg_len = sizeof(msg) - 1;
  byte_t key[16], expected_mic[16], expected_hmac[HMAC_SIZE], value[HMAC_SIZE], mic[16];
  from_hex("2b7e151628aed2a6abf7158809cf4f3c", key, 16);
  from_hex(mic_hex, expected_mic, 16);
  from_hex(hmac_hex, expected_hmac, HMAC_SIZE);

  HMACContext ctx;
  check(ASDCP_SUCCESS(ctx.InitKey(key, set_type)), "init", name);
  check(ASDCP_SUCCESS(ctx.GetMICKey(mic)) && memcmp(mic, expected_mic, 16) == 0, "MIC key", name);

  check(ASDCP_SUCCESS(ctx.Update((const byte_t*)msg, 10))
	&& ASDCP_SUCCESS(ctx.Update((const byte_t*)msg + 10, msg_len - 10))
	&& ASDCP_SUCCESS(ctx.Finalize())
	&& ASDCP_SUCCESS(ctx.GetHMACValue(value))
	&& memcmp(value, expected_hmac, HMAC_SIZE) == 0, "HMAC value", name);
  check(ASDCP_SUCCESS(ctx.TestHMACValue(expected_hmac)), "TestHMACValue accepts the value", name);
  expected_hmac[0] ^= 1;
  check(ASDCP_FAILURE(ctx.TestHMACValue(expected_hmac)), "TestHMACValue rejects a changed value", name);
}

int
main()
{
  test_aes();
  test_fips197();
  test_hmac(LS_MXF_INTEROP, "interop", "135ade121a3c38f30fcfd287b6ea5ae8",
	    "134c1fb737901340a7f6509673595bf16f122d6d");
  test_hmac(LS_MXF_SMPTE, "smpte", "dc8b751a8c1beceda590172ffed8af44",
	    "9b84c0ac785f68c4c808344a4ce0301c3c6f0f84");

  if ( s_failures )
    {
      fprintf(stderr, "%d check(s) failed\n", s_failures);
      return 1;
    }

  printf("aes-hmac-test: all checks passed\n");
  return 0;
}
