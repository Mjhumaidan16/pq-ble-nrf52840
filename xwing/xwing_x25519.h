/*
 * X25519 backend used by X-Wing (RFC 7748, scalar clamped by the backend).
 * Selected at build time by Kconfig (xwing/Kconfig.xwing):
 *   XWING_X25519_MONOCYPHER  Monocypher 4.0.3, portable C (the original baseline)
 *   XWING_X25519_OBERON      nrf_oberon ocrypto, Cortex-M4 optimised software
 *   XWING_X25519_CC3XX       CryptoCell CC310 hardware through the PSA Crypto API
 */
#ifndef XWING_X25519_H_
#define XWING_X25519_H_

#include <stdint.h>

/* 0 on success. Must be called once before the other functions (no-op for software backends). */
int xw_x25519_init(void);
/* out = X25519(k, u). 0 on success. */
int xw_x25519(uint8_t out[32], const uint8_t k[32], const uint8_t u[32]);
/* out = X25519(k, 9). 0 on success. */
int xw_x25519_base(uint8_t out[32], const uint8_t k[32]);
/* Drop any cached key material (CC3XX backend caches one imported scalar; no-op otherwise). */
void xw_x25519_flush(void);
/* human-readable backend name */
const char *xw_x25519_backend(void);

#endif
