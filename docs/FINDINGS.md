# Audit findings (2026-12-18)

Findings of the conformance audit of nine SMPTE standards (`docs/conformance/`) and of the related code reading. Nothing here is fixed yet; this file is the work list for later. Line numbers refer to the `fix-warnings` branch at 396122a. Findings come from reading the code; only the BER one was confirmed by hand.

## 1. Standards referenced by the code

1. MXF base: ST 336 (KLV), 330 (UMID), 377-1 (MXF), 377-4 (MCA), 379-1 (Generic Container), 381-1 (MPEG), 382 (WAV/AES3), 390 (OP-Atom), 410 (Generic Stream), 422 (JPEG 2000), RP 210 (dictionary).
1. DCP: ST 428-1, 428-11, 428-12, 428-21; ST 429-2, -3, -4, -5, -6, -7, -10, -13, -14; ST 430-6 (MIC keys).
1. IMF / AS-02: ST 2067-5, -20, -21, -50, -201 (IAB); ST 2065-5 (ACES); ST 2124 (JPEG XS); RDD 47 (ISXD); ST 2052-1 and RP 2057 (timed text).
1. Others: ST 2084 (PQ), 2095-1 (pink noise), 2098-2 (IAB), 268 (DPX), 170 and 240 (colorimetry).

Audited (PDF and Markdown extract in `JaumeAP/normativas`): ST 377-1:2019, 377-4:2021, 379-1:2009, 381-1:2005, 382:2023, 390:2011, 428-12:2013, 2067-201:2026, 2098-2:2022. Not audited for lack of the text: the ST 429 series, ST 2067-5/-20/-21/-50, ST 422, ST 2124, ST 2065-5, RDD 47. Several audited editions are newer than the ones the code cites (ST 377-1 2004/2011, ST 382 2007).

## 2. Status counts

| Standard    | met | partly met | not met | not applicable | unverified |
| ----------- | --- | ---------- | ------- | -------------- | ---------- |
| ST 377-1    | 4   | 46         | 8       | 2              | 0          |
| ST 377-4    | 0   | 23         | 3       | 2              | 0          |
| ST 379-1    | 5   | 14         | 2       | 1              | 0          |
| ST 381-1    | 3   | 18         | 6       | 3              | 0          |
| ST 382      | 3   | 15         | 6       | 5              | 0          |
| ST 390      | 0   | 22         | 1       | 3              | 1          |
| ST 428-12   | 0   | 12         | 0       | 2              | 1          |
| ST 2067-201 | 0   | 34         | 4       | 3              | 0          |
| ST 2098-2   | 5   | 4          | 0       | 6              | 0          |

Most rows are `partly met` because no test checks them against the standard. `tests/` now holds small media fixtures, so `make check` runs CineCert's wrap and extract scripts, and `src/fixture-mxf-test.cpp` checks the essence element keys, lengths and values of the wrapped WAV and MPEG-2 fixtures against ST 379-1, ST 381-1 and ST 382, frame-wrapped and, with AS-02, clip-wrapped (the `met` rows of those three standards).

## 3. Group 1: fixable without changing what is written for DCP

1. Short-form BER lengths are rejected on read (ST377-1-25, ST379-1-06): `src/KM_util.cpp:658` (`read_BER`), `src/KM_util.h:151` (`BER_length`), `src/KLV.cpp:101`; `src/h__Reader.cpp:212` also requires at least 4 bytes. Affects MXF written by other tools.
1. Local sets with 2-byte tags and BER lengths (key byte 6 = 0x13) cannot be read (ST377-1-27): `src/MXFTypes.cpp:467`.
1. 20-bit audio: `CalcSampleSize` is `(bits/8) * channels` (`src/AS_DCP.h:904`, `src/AS_02.h:101`), giving 2 bytes instead of 3; `src/Wav.cpp:48` uses `(bits+7)/8` (ST382-06).
1. AIFF input: big-endian samples are copied without a byte swap (`src/PCM_Parser.cpp:118-131, 173`), and `BlockAlign` is `sampleSize/8` without the channel count (`src/Wav.cpp:274`), so `AvgBps` is wrong too (ST382-07, ST382-16).
1. WAV `WAVE_FORMAT_EXTENSIBLE`: the subformat GUID is not checked (`src/Wav.cpp:179`), so 32-bit float is wrapped as integer PCM without a warning.
1. WAV header: the `data` chunk must start within the first 32 KiB (`MaxWavHeader`, `src/Wav.h:85`); a BWF with a large `bext`/`iXML` or padding fails.
1. MCA configuration parser (`src/MXF.cpp`):
   1. The last channel before `)` is not checked with `ul_is_an_mca_channel` (`src/MXF.cpp:1819-1838`), so `51(L,R,C,LFE,Ls,51)` writes a soundfield UL into a channel label (ST377-4-14).
   1. `used_soundfields` is searched but never filled: a repeated group makes two soundfield group descriptors; a string ending in an open `51(` leaves an empty group (ST377-4-16).
   1. A GroupOfSoundfieldGroupsLabelSubDescriptor is never created.
1. `src/MDD.cpp:1819` names the Rtrs UL `DCAudioChannel_Ltrs` (duplicate of line 1816); `src/MDD.h:624` expects `MDD_DCAudioChannel_Rtrs`.
1. ST 377-4 optional items 0x24 to 0x28 (Content Subtype, Content Differentiator, Spoken Language Attribute, Additional Spoken Languages and their attributes) are missing from `Metadata.h`/`MDD.cpp`; they are lost when a file is rewritten.
1. IAB:
   1. `as-02-wrap-iab.cpp:434` hard-codes 48 kHz; a 96 kHz stream gets 48000 in its descriptor (ST2067-201-17).
   1. Without `-g`, the RFC 5646 language item is written empty instead of absent (`as-02-wrap-iab.cpp:399`, `optional_property::operator=` sets has_value) (ST2067-201-28).
   1. `as-02-unwrap.cpp:1060` overwrites `last_frame` with ContainerDuration after the fallbacks at 1028-1056; a file without it unwraps zero frames, and line 1028 calls `get()` on a possibly empty optional.
   1. `AS_02_IAB.cpp:654-660`: a zero-length IAFrame returns the previous frame's size.
   1. `ReadFrame` does not check PreambleTag 0x01 or IAFrameTag 0x02.
   1. `-m` goes through `atoi` into `ui32_t`, then `OpenWrite` takes `ui16_t`: values above 65535 are truncated.
1. MPEG-2 reader: frame type is read from flag bits 5,4 (`src/AS_DCP_MPEG2.cpp:309`) but `FrameType()` uses bits 1,0 (`:286`); strict files report `FRAME_U` (ST381-1-21). A GOP header without a preceding sequence header returns `RESULT_STATE` (`src/MPEG2_Parser.cpp:154-157`) (ST381-1-04).
1. MXF reader: no Random Index Pack fallback when the header's FooterPartition is 0 (ST377-1-11); a header gap under 20 bytes returns `RESULT_FAIL` instead of padding (ST377-1-22); Primer dynamic tags can wrap after 256 entries (ST377-1-34); an old version-1 Fill key is kept as an unknown packet (ST377-1-23).

## 4. Group 2: changes the written files (check against DCP servers and ST 429 first)

1. AS-DCP writes Partition Minor Version 2 (`src/MXF.cpp:284`, `src/AS_DCP_internal.h:138, 671`) and Preface Version 258, the ST 377:2004 values; ST 377-1:2019 requires 3 and 259. AS-02 already writes 3 and 259. ST 429-3 cites the 2004 edition (ST377-1-07, ST377-1-38).
1. Encrypted files: the Partition Pack and Preface EssenceContainers lack the plaintext WrappingUL (`src/AS_DCP_internal.h:838-845`) (ST377-1-17, -39). ST 429-6 may require this; not checked.
1. Local-set lengths are never switched to BER: a property over 65535 bytes fails with `RESULT_KLV_CODING` (`src/MXFTypes.cpp:635`) (ST377-1-26).
1. The index table is parsed through the Primer (`src/h__Reader.cpp:151`, `src/MXFTypes.cpp:492`), which ST 377-1 9.2 forbids (ST377-1-35).
1. The header is keyed Closed and Complete from open time; an interrupted write leaves a header that claims to be complete (ST377-1-05, ST390-06).
1. Only 11-byte index entries are written, without slice offsets or PosTable (ST377-1-53).
1. MCA: the `chFSKSync` tag symbol is 9 characters, ST 377-4 allows 2 to 8 (`src/MXF.cpp:1987`) (ST377-4-09); the spoken language (default `en-US`, `src/MXF.h:525`, `asdcp-wrap.cpp:518-520`) is written on every channel including LFE, FSK and SLVS (ST377-4-20).
1. MPEG-2 (`src/AS_DCP_MPEG2.cpp`):
   1. `MPEG2_VESWrappingFrame` ends in `60 00` (`src/MDD.cpp:69-70`); Table 6 wants byte 16 = 01h (ST381-1-07).
   1. MaxGOP and BPictureCount are 1 byte (`src/Metadata.h:636-637`, `src/Metadata.cpp:2608, 2612`); the standard says UInt16 (ST381-1-12).
   1. Temporal Offset is `-temporal_reference` (`:646`), correct only for I-only streams (ST381-1-17).
   1. Index flags: random access from closed_gop alone and sequence-header bit from the GOP header (`:636-643`); offsets in `i8_t` wrap instead of clipping and bit 3 is never set (`:646-648`) (ST381-1-19, -20, -22).
1. WAV: the BWF `bext` chunk is dropped (`src/Wav.cpp:192-195`); no peak-envelope properties (the only dictionary entry has local tag 3D.0E where ST 382 Table A.1 says 3D.31, `src/MDD.cpp:722-724`); no Wave Audio Physical Descriptor (ST382-19, -20, -21). `asdcp-unwrap` writes a plain WAV (format 1) or RF64, never BWF.
1. IAB descriptor: Reference Image Edit Rate, Reference Audio Alignment Level, MCA Title and Title Version are never written ("should") (ST2067-201-23, -29); MCAChannelID is not cleared on the soundfield subdescriptor.
1. OP-Atom: the default `WriterInfo` (`src/AS_DCP.h:396`) is the Interop label set, which is not ST 390 conformant; only `LS_MXF_SMPTE` is. The reader matches all 16 bytes of the OP-Atom label, so a label with byte 14 = 01h to 03h falls back to `LS_MXF_UNKNOWN` (ST390-14, -15).

## 5. Deliberate, not to change

1. Dolby Atmos private keys (`src/MDD.cpp:1191, 1194`) fall outside ST 379-1 Tables 2 and 3: they are privately registered by Dolby (ST379-1-19).
1. Partition packs carry two essence container entries (`ASDCP_GCMULTI_PATCH`, `src/h__Writer.cpp:307`), against ST 390 8.1 but required by ST 429-3 (ST390-16).

## 6. Safe to fix: no change to the files written today for valid input

The DCP and IMF track files that asdcplib writes for valid input today are what current servers and validators accept, so these fixes must leave those bytes unchanged. Each item below only (a) makes the reader accept more valid files, (b) rejects or corrects input that today produces a broken file, or (c) changes a file only on an error path. To prove it, wrap the `tests/` fixtures before and after the fix and compare the MXF files byte for byte (except the random UUIDs and dates).

Reader only (written files unchanged):

1. Accept short-form BER lengths (`src/KM_util.cpp:658`, `src/KM_util.h:151`, `src/KLV.cpp:101`, `src/h__Reader.cpp:212`) (ST377-1-25, ST379-1-06).
1. Accept local sets with BER lengths, key byte 6 = 0x13 (`src/MXFTypes.cpp:467`) (ST377-1-27).
1. Find the footer through the Random Index Pack when the header's FooterPartition is 0 (ST377-1-11).
1. Treat the version-1 Fill key as fill (ST377-1-23).
1. Recognise the OP-Atom label with byte 14 = 01h to 03h (ST390-14).
1. Read the MPEG-2 frame type from flag bits 1,0 as `FrameType()` does (`src/AS_DCP_MPEG2.cpp:309`) (ST381-1-21).
1. Parse the index table with its static local tags instead of the Primer (ST377-1-35).
1. Keep the ST 377-4 optional items 0x24 to 0x28 when a file is read and rewritten: dictionary entries only, written only when present (ST377-4-07).
1. IAB `ReadFrame`: set the size of a zero-length frame, and check PreambleTag 0x01 and IAFrameTag 0x02 (`src/AS_02_IAB.cpp:654-660`); valid frames always carry both tags.
1. `as-02-unwrap`: keep the fallback frame count when ContainerDuration is absent (`src/as-02-unwrap.cpp:1028-1060`).

Input that today produces a broken file or an error (valid input unchanged):

1. 20-bit audio: `CalcSampleSize` with `(bits + 7) / 8` (`src/AS_DCP.h:904`, `src/AS_02.h:101`); 16-bit and 24-bit give the same value (ST382-06).
1. AIFF: swap the big-endian samples and multiply BlockAlign by the channel count (`src/PCM_Parser.cpp`, `src/Wav.cpp:274`) (ST382-07, ST382-16).
1. WAV EXTENSIBLE: reject a subformat other than integer PCM (`src/Wav.cpp:179`).
1. WAV: find the `data` chunk past the first 32 KiB (`MaxWavHeader`, `src/Wav.h:85`).
1. MPEG-2 input: accept a GOP header without a preceding sequence header (`src/MPEG2_Parser.cpp:154-157`) (ST381-1-04).
1. MCA configuration strings: check the last channel before `)`, reject a repeated soundfield group and an unclosed `51(` (`src/MXF.cpp:1819-1838`) (ST377-4-14, ST377-4-16). Valid strings give the same labels.
1. `src/MDD.cpp:1819`: rename the Rtrs entry from `DCAudioChannel_Ltrs` to `DCAudioChannel_Rtrs`. The label is looked up by index (`MDD_DCAudioChannel_Rtrs`), so the UL written is already right; only the name shown in dumps and name lookups changes.
1. `as-02-wrap-iab`: read the sample rate from the stream instead of 48 kHz (`as-02-wrap-iab.cpp:434`); 48 kHz streams are unchanged (ST2067-201-17).
1. `as-02-wrap-iab -m`: reject values above 65535 instead of truncating them.
1. Primer: fail instead of wrapping dynamic local tags past 256 entries (ST377-1-34).
1. Header metadata: pad a gap under 20 bytes instead of returning `RESULT_FAIL` (ST377-1-22).
1. Local sets: use BER lengths for a property over 65535 bytes, which today fails with `RESULT_KLV_CODING` (`src/MXFTypes.cpp:635`) (ST377-1-26).

Only on an error path:

1. Write the header partition as Open Incomplete at open time; `Finalize` rewrites it Closed Complete as today, so a finished file is unchanged and only an interrupted write differs (ST377-1-05, ST390-06).

Changes the bytes of files written today, so not in this list: the ST 377-1:2004 version numbers, the two essence container entries (`GCMULTI`), the Interop default label set, the `chFSKSync` symbol, the spoken language on LFE and FSK, the MPEG-2 container label byte 16, MaxGOP and BPictureCount width, Temporal Offset and index flags, the encrypted essence container list, BWF metadata (`bext`, peak envelope, physical descriptor), the IAB empty language item and the missing IAB "should" properties, MCAChannelID on the soundfield subdescriptor, and index slice offsets.

## 7. Other notes

1. Audio file access: asdcplib reads WAV, RF64 and AIFF with its own parser (`src/Wav.cpp`, `src/PCM_Parser.cpp`) over Kumu's POSIX file I/O (`KM_fileio`); no libsndfile, no AudioToolbox. The CoreFoundation and CoreServices frameworks are linked only for Xerces-C. Only integer PCM (format 1 and EXTENSIBLE) is accepted; BWF is read as plain WAV.
1. Crypto library: upstream builds and tests with OpenSSL (Ubuntu system package in CI; CMake looks for `crypto`/`libeay32`). LibreSSL is only mentioned in `CHANGES` as an alternative and is never tested. The fork builds with OpenSSL 4.1.1 (macOS) and the system OpenSSL (CI). The LibreSSL fallback in `m4/ax_lib_openssl.m4` only skips the version check.
