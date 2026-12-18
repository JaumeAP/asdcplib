Title: NIST FIPS 197-upd1 Advanced Encryption Standard (AES)
Edition: 2023 (update 1 of the 2001 standard)
Publisher: NIST
Source: pdf/NIST_FIPS197-upd1.pdf

asdcplib encrypts and decrypts track file essence with AES-128 in CBC mode (SMPTE ST 429-6), through OpenSSL EVP in src/AS_DCP_AES.cpp. FIPS 197 defines the block cipher only; the CBC mode is SP 800-38A, which the same test also checks. AS_DCP.h declares FIPS 197 without an edition; update 1 changes no algorithm values.

| ID         | Requirement                              | Quote                                                                                                                                 | Code                                          | Test                                | Status         | Reason                                                                             |
| ---------- | ---------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------- | ----------------------------------- | -------------- | ---------------------------------------------------------------------------------- |
| FIPS197-01 | AES-128 cipher (5.1, Appendix B)         | The transformation of blocks that underlies AES-128, AES-192, and AES-256                                                             | src/AS_DCP_AES.cpp:72, src/AS_DCP_AES.cpp:157 | src/aes-hmac-test.cpp::test_fips197 | met            | Appendix B block encrypts to 3925841d02dc09fbdc118597196a0b32 (one block, zero IV) |
| FIPS197-02 | AES-128 inverse cipher (5.3, Appendix B) | The AES algorithm is capable of using cryptographic keys of 128, 192, and 256 bits to encrypt and decrypt data in blocks of 128 bits. | src/AS_DCP_AES.cpp:72, src/AS_DCP_AES.cpp:234 | src/aes-hmac-test.cpp::test_fips197 | met            | Appendix B ciphertext decrypts back to the input block                             |
| FIPS197-03 | AES-192 and AES-256                      | This Standard specifes three instantiations of Rijndael: AES-128, AES-192, and AES-256                                                | -                                             | -                                   | not applicable | asdcplib uses only 128-bit keys (ST 429-6); it has no 192 or 256-bit path          |
