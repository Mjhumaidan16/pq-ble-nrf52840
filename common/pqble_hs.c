/* pqble_hs.c - see pqble_hs.h */
#include "pqble_hs.h"

#include <string.h>
#include "monocypher.h"

static const uint8_t label_v1[] = "pqble-v1";

void pqble_hmac_sha3_256(uint8_t out[32], const uint8_t *key, size_t key_len,
			 const uint8_t *m1, size_t l1, const uint8_t *m2, size_t l2)
{
	uint8_t k[SHA3_256_RATE];
	uint8_t pad[SHA3_256_RATE];
	uint8_t inner[32];
	sha3_256incctx c;

	memset(k, 0, sizeof(k));
	if (key_len > sizeof(k)) {
		sha3_256(k, key, key_len);
	} else {
		memcpy(k, key, key_len);
	}
	for (size_t i = 0; i < sizeof(pad); i++) {
		pad[i] = k[i] ^ 0x36;
	}
	sha3_256_inc_init(&c);
	sha3_256_inc_absorb(&c, pad, sizeof(pad));
	if (l1) {
		sha3_256_inc_absorb(&c, m1, l1);
	}
	if (l2) {
		sha3_256_inc_absorb(&c, m2, l2);
	}
	sha3_256_inc_finalize(inner, &c);

	for (size_t i = 0; i < sizeof(pad); i++) {
		pad[i] = k[i] ^ 0x5c;
	}
	sha3_256_inc_init(&c);
	sha3_256_inc_absorb(&c, pad, sizeof(pad));
	sha3_256_inc_absorb(&c, inner, sizeof(inner));
	sha3_256_inc_finalize(out, &c);

	crypto_wipe(k, sizeof(k));
	crypto_wipe(pad, sizeof(pad));
	crypto_wipe(inner, sizeof(inner));
	crypto_wipe(&c, sizeof(c));
}

void pqble_hs_start(struct pqble_hs *hs)
{
	memset(hs, 0, sizeof(*hs));
	sha3_256_inc_init(&hs->th_ctx);
	sha3_256_inc_absorb(&hs->th_ctx, label_v1, sizeof(label_v1) - 1);
}

void pqble_hs_absorb(struct pqble_hs *hs, uint8_t type, const uint8_t *msg, uint16_t len)
{
	uint8_t h[3] = {type, (uint8_t)(len & 0xff), (uint8_t)(len >> 8)};

	sha3_256_inc_absorb(&hs->th_ctx, h, sizeof(h));
	sha3_256_inc_absorb(&hs->th_ctx, msg, len);
}

void pqble_hs_derive(struct pqble_hs *hs)
{
	static const uint8_t l_conf[] = "pqble-v1 confirm";
	static const uint8_t l_sess[] = "pqble-v1 session";
	static const uint8_t l_resp[] = "responder";
	static const uint8_t l_init[] = "initiator";
	static const uint8_t l_fp[] = "pqble-v1 fp";
	uint8_t fpin[sizeof(l_fp) - 1 + 32];
	uint8_t d[32];

	sha3_256_inc_finalize(hs->th, &hs->th_ctx);
	pqble_hmac_sha3_256(hs->k_conf, hs->ss, 32, l_conf, sizeof(l_conf) - 1, hs->th, 32);
	pqble_hmac_sha3_256(hs->k_sess, hs->ss, 32, l_sess, sizeof(l_sess) - 1, hs->th, 32);
	pqble_hmac_sha3_256(hs->tag_p, hs->k_conf, 32, l_resp, sizeof(l_resp) - 1, hs->th, 32);
	pqble_hmac_sha3_256(hs->tag_c, hs->k_conf, 32, l_init, sizeof(l_init) - 1, hs->th, 32);
	memcpy(fpin, l_fp, sizeof(l_fp) - 1);
	memcpy(&fpin[sizeof(l_fp) - 1], hs->k_sess, 32);
	sha3_256(d, fpin, sizeof(fpin));
	memcpy(hs->fp, d, PQBLE_HS_FP_LEN);
	crypto_wipe(fpin, sizeof(fpin));
}

int pqble_hs_tag_eq(const uint8_t a[32], const uint8_t b[32])
{
	return crypto_verify32(a, b);
}

void pqble_hs_wipe(struct pqble_hs *hs)
{
	crypto_wipe(hs, sizeof(*hs));
}
