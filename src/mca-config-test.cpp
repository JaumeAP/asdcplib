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

/*! \file    mca-config-test.cpp
    \brief   Checks the MCA configuration string parser (asdcp-wrap -m, as-02-wrap -m).

  The syntax is the one in the usage text of asdcp-wrap: channels are listed in order,
  "-" is an unlabeled channel, and "51(L,R,C,LFE,Ls,Rs)" is a soundfield group of
  channels. A group is closed by ')' and holds channel labels only (ST 377-4: a channel
  label names a channel, a soundfield group label names a group).
*/

#include "MXF.h"

#include <cstdio>
#include <string>

using namespace ASDCP;

static int s_failures = 0;

static void
check(bool ok, const std::string& what)
{
  if ( ! ok )
    {
      fprintf(stderr, "FAIL: %s\n", what.c_str());
      ++s_failures;
    }
}

static void
accepts(const std::string& s, ui32_t channels, size_t descriptors)
{
  MXF::ASDCP_MCAConfigParser parser(&DefaultSMPTEDict());
  bool ok = parser.DecodeString(s);
  check(ok, "accepts \"" + s + "\"");

  if ( ok )
    {
      check(parser.ChannelCount() == channels, "channel count of \"" + s + "\"");
      check(parser.size() == descriptors, "descriptor count of \"" + s + "\"");
    }
}

static void
rejects(const std::string& s)
{
  MXF::ASDCP_MCAConfigParser parser(&DefaultSMPTEDict());
  check(! parser.DecodeString(s), "rejects \"" + s + "\"");
}

int
main(int, const char**)
{
  // one group of six channels: 1 group descriptor and 6 channel descriptors
  accepts("51(L,R,C,LFE,Ls,Rs)", 6, 7);
  // plus two channels outside the group
  accepts("51(L,R,C,LFE,Ls,Rs),HI,VIN", 8, 9);
  // an unlabeled channel counts as a channel and has no descriptor
  accepts("L,R,-", 3, 2);

  // the last channel of a group must be a channel label, as the others are
  rejects("51(L,R,C,LFE,Ls,51)");
  rejects("51(L,R,C,LFE,Ls,71)");
  // a group that is not closed
  rejects("51(L,R,C,LFE,Ls,Rs");
  rejects("51(L,R,C,LFE,Ls,");
  // other malformed strings
  rejects("51(L,R,C,LFE,Ls,Rs))");
  rejects("(L,R)");
  rejects("51()");
  rejects("XX(L,R)");

  if ( s_failures == 0 )
    printf("mca-config-test: all checks passed\n");

  return s_failures == 0 ? 0 : 1;
}
