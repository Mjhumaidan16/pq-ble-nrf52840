/*
 * pqble_hs.h - handshake cryptography shared by both roles (Step 8).
 *
 * Message flow (all messages use the pqble_proto.h fragment framing):
 *   C -> P  START      4 B   run id (uint32 LE); asks P for a fresh handshake
 *   P -> C  PK      1216 B   X-Wing encapsulation key from a fresh random seed
 *   C -> P  CT      1120 B   X-Wing ciphertext (C encapsulates to PK)
 *   P -> C  CONFIRM_P 32 B   tag_P
 *   C -> P  CONFIRM_C 32 B   tag_C
 *   either  ABORT      1 B   reason code; both sides wipe state
 *
 * Transcript hash  TH = SHA3-256("pqble-v1" || for each of START, PK, CT:
 *                                type(1) || len(2, LE) || payload)
 * Keys (HMAC-SHA3-256, keyed with the X-Wing shared secret ss):
 *   K_conf = HMAC(ss, "pqble-v1 confirm" || TH)
 *   K_sess = HMAC(ss, "pqble-v1 session" || TH)
 *   tag_P  = HMAC(K_conf, "responder" || TH)    (sent first: proves P decapsulated)
 *   tag_C  = HMAC(K_conf, "initiator" || TH)
 *   fingerprint = first 8 bytes of SHA3-256("pqble-v1 fp" || K_sess)  (printed, never the key)
 * Tags are compared in constant time.
 */
#ifndef PQBLE_HS_H_
#define PQBLE_HS_H_

#include <stdint.h>
#include <stddef.h>
#include "fips202.h"

#define PQBLE_HS_KEY_LEN 32
#define PQBLE_HS_FP_LEN  8

struct pqble_hs {
	sha3_256incctx th_ctx;
	uint8_t th[32];
	uint8_t ss[32];
	uint8_t k_conf[32];
	uint8_t k_sess[32];
	uint8_t tag_p[32];
	uint8_t tag_c[32];
	uint8_t fp[PQBLE_HS_FP_LEN];
};

void pqble_hs_start(struct pqble_hs *hs);
void pqble_hs_absorb(struct pqble_hs *hs, uint8_t type, const uint8_t *msg, uint16_t len);
/* Finalises TH and derives K_conf, K_sess, both tags and the fingerprint from hs->ss. */
void pqble_hs_derive(struct pqble_hs *hs);
/* 0 if equal (constant time), -1 otherwise */
int pqble_hs_tag_eq(const uint8_t a[32], const uint8_t b[32]);
void pqble_hs_wipe(struct pqble_hs *hs);

void pqble_hmac_sha3_256(uint8_t out[32], const uint8_t *key, size_t key_len,
			 const uint8_t *m1, size_t l1, const uint8_t *m2, size_t l2);

#endif
