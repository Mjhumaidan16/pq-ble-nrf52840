/*
 * ML-KEM-768 (FIPS 203) backend used by X-Wing. Both backends use the FIPS 203 key and
 * ciphertext encodings, so keys and ciphertexts are interchangeable.
 *   XWING_MLKEM_PQCLEAN  PQClean ml-kem-768 "clean" (portable reference C), the original baseline
 *   XWING_MLKEM_OBERON   nrf_oberon ocrypto_ml_kem768 (Cortex-M optimised, shipped with NCS)
 */
#ifndef XWING_MLKEM_H_
#define XWING_MLKEM_H_

#include <stdint.h>

/* coins = d || z (64 B): ML-KEM.KeyGen_internal(d, z) */
void xw_mlkem_keypair(uint8_t pk[1184], uint8_t sk[2400], const uint8_t coins[64]);
/* ML-KEM.Encaps_internal(ek, m) */
void xw_mlkem_enc(uint8_t ct[1088], uint8_t ss[32], const uint8_t pk[1184], const uint8_t m[32]);
/* ML-KEM.Decaps (implicit rejection) */
void xw_mlkem_dec(uint8_t ss[32], const uint8_t ct[1088], const uint8_t sk[2400]);
const char *xw_mlkem_backend(void);

#endif
