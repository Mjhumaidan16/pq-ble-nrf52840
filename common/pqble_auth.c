/* pqble_auth.c - see pqble_auth.h */
#include "pqble_auth.h"

#include <string.h>
#include <zephyr/kernel.h>
#include "fips202.h"
#include "pqble_hs.h"
#include "monocypher.h"

/* test PSK = SHAKE256("pqble test psk"), derived at init */
static uint8_t psk[32];

#if defined(CONFIG_PQBLE_AUTH_SIG_P) || defined(CONFIG_PQBLE_AUTH_SIG_MUTUAL)
#include <ocrypto_ml_dsa44.h>

/* "f" (fast) variant for signing: 39 KB static context, about half the mean signing time of
 * "m" (auth_bench). Keygen and verify use the "m" code on the first part of the same context
 * (the f layout extends the m layout, as ocrypto_ml_dsa44.h itself relies on). */
static ocrypto_ml_dsa44_ctx_f dsa_ctx;
#define DSA_CTX_M ((ocrypto_ml_dsa44_ctx_m *)&dsa_ctx)
static uint8_t own_sk[ocrypto_ml_dsa44_SK_SIZE];
static uint8_t peer_pk[ocrypto_ml_dsa44_PK_SIZE];
static enum pqble_role me;
static const uint8_t ctx_p[] = "pqble-v1 auth-P";
static const uint8_t ctx_c[] = "pqble-v1 auth-C";

BUILD_ASSERT(ocrypto_ml_dsa44_SIG_SIZE == 2420, "PQBLE_SIG_LEN mismatch");

static void id_seed(uint8_t z[32], enum pqble_role r)
{
	static const char id_p[] = "pqble test identity P";
	static const char id_c[] = "pqble test identity C";

	shake256(z, 32, (const uint8_t *)(r == PQBLE_ROLE_P ? id_p : id_c), sizeof(id_p) - 1);
}
#endif

int pqble_auth_init(enum pqble_role self)
{
	shake256(psk, sizeof(psk), (const uint8_t *)"pqble test psk", 14);
#if defined(CONFIG_PQBLE_AUTH_SIG_P) || defined(CONFIG_PQBLE_AUTH_SIG_MUTUAL)
	static uint8_t tmp_pk[ocrypto_ml_dsa44_PK_SIZE];
	static uint8_t tmp_sk[ocrypto_ml_dsa44_SK_SIZE];
	uint8_t z[32];
	int r;

	me = self;
	id_seed(z, self);
	r = ocrypto_ml_dsa44_key_pair_m(DSA_CTX_M, own_sk, tmp_pk, z);
	id_seed(z, self == PQBLE_ROLE_P ? PQBLE_ROLE_C : PQBLE_ROLE_P);
	r |= ocrypto_ml_dsa44_key_pair_m(DSA_CTX_M, tmp_sk, peer_pk, z);
	crypto_wipe(tmp_sk, sizeof(tmp_sk));
	crypto_wipe(z, sizeof(z));
	crypto_wipe(&dsa_ctx, sizeof(dsa_ctx));
	return r ? -1 : 0;
#else
	ARG_UNUSED(self);
	return 0;
#endif
}

void pqble_auth_psk_mix(uint8_t ss[32])
{
	static const uint8_t l_psk[] = "pqble-v1 psk";
	uint8_t out[32];

	pqble_hmac_sha3_256(out, psk, sizeof(psk), l_psk, sizeof(l_psk) - 1, ss, 32);
	memcpy(ss, out, 32);
	crypto_wipe(out, sizeof(out));
}

int pqble_auth_sign(uint8_t *sig, const uint8_t th[32], const uint8_t rnd[32])
{
#if defined(CONFIG_PQBLE_AUTH_SIG_P) || defined(CONFIG_PQBLE_AUTH_SIG_MUTUAL)
	const uint8_t *c = me == PQBLE_ROLE_P ? ctx_p : ctx_c;
	int r = ocrypto_ml_dsa44_sign_f(&dsa_ctx, sig, th, 32, c, sizeof(ctx_p) - 1, own_sk, rnd);

	crypto_wipe(&dsa_ctx, sizeof(dsa_ctx));
	return r ? -1 : 0;
#else
	ARG_UNUSED(sig);
	ARG_UNUSED(th);
	ARG_UNUSED(rnd);
	return -1;
#endif
}

int pqble_auth_verify(const uint8_t *sig, const uint8_t th[32])
{
#if defined(CONFIG_PQBLE_AUTH_SIG_P) || defined(CONFIG_PQBLE_AUTH_SIG_MUTUAL)
	const uint8_t *c = me == PQBLE_ROLE_P ? ctx_c : ctx_p; /* the peer's context */

	return ocrypto_ml_dsa44_verify_m(DSA_CTX_M, sig, th, 32, c, sizeof(ctx_p) - 1, peer_pk) ? -1
												 : 0;
#else
	ARG_UNUSED(sig);
	ARG_UNUSED(th);
	return -1;
#endif
}

const char *pqble_auth_mode(void)
{
	return IS_ENABLED(CONFIG_PQBLE_AUTH_PSK)	  ? "psk"
	       : IS_ENABLED(CONFIG_PQBLE_AUTH_SIG_P)	  ? "mldsa44-responder"
	       : IS_ENABLED(CONFIG_PQBLE_AUTH_SIG_MUTUAL) ? "mldsa44-mutual"
							  : "none";
}
