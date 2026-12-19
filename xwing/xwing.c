/* X-Wing, draft-connolly-cfrg-xwing-kem-11, section 5. See xwing.h. */
#include "xwing.h"

#include <string.h>
#include <zephyr/kernel.h>

#include "fips202.h"
#include "kem.h"
#include "monocypher.h"
#include "xwing_x25519.h"
#include "xwing_mlkem.h"

static const uint8_t xwing_label[6] = {0x5c, 0x2e, 0x2f, 0x2f, 0x5e, 0x5c}; /* "\./" "/^\" */

void xwing_wipe(void *p, unsigned int n)
{
	crypto_wipe(p, n);
}

/* X25519(k, u), RFC 7748 (backend clamps the scalar). Backend: xwing_x25519.c. */
static void x25519(uint8_t out[32], const uint8_t k[32], const uint8_t u[32])
{
	if (xw_x25519(out, k, u) != 0) {
		memset(out, 0, 32);
		k_panic();
	}
}

static void x25519_base(uint8_t out[32], const uint8_t k[32])
{
	if (xw_x25519_base(out, k) != 0) {
		memset(out, 0, 32);
		k_panic();
	}
}

void xwing_expand(struct xwing_dk *dk, const uint8_t seed[XWING_SEED_LEN])
{
	uint8_t expanded[96];

	/* expanded = SHAKE256(sk, 96 bytes) */
	shake256(expanded, sizeof(expanded), seed, XWING_SEED_LEN);
	/* (pk_M, sk_M) = ML-KEM-768.KeyGen_internal(d = expanded[0:32], z = expanded[32:64]);
	 * PQClean's keypair_derand takes coins = d || z.
	 */
	xw_mlkem_keypair(dk->pk, dk->sk_m, expanded);
	/* sk_X = expanded[64:96], pk_X = X25519(sk_X, base) */
	memcpy(dk->sk_x, &expanded[64], 32);
	x25519_base(&dk->pk[XWING_MLKEM_PK_LEN], dk->sk_x);
	xwing_wipe(expanded, sizeof(expanded));
}

void xwing_keygen_derand(uint8_t pk[XWING_PK_LEN], struct xwing_dk *dk,
			 const uint8_t seed[XWING_SEED_LEN])
{
	xwing_expand(dk, seed);
	memcpy(pk, dk->pk, XWING_PK_LEN);
}

void xwing_combiner(uint8_t ss[XWING_SS_LEN], const uint8_t ss_m[32], const uint8_t ss_x[32],
		    const uint8_t ct_x[32], const uint8_t pk_x[32])
{
	uint8_t buf[32 * 4 + sizeof(xwing_label)];

	memcpy(&buf[0], ss_m, 32);
	memcpy(&buf[32], ss_x, 32);
	memcpy(&buf[64], ct_x, 32);
	memcpy(&buf[96], pk_x, 32);
	memcpy(&buf[128], xwing_label, sizeof(xwing_label));
	sha3_256(ss, buf, sizeof(buf));
	xwing_wipe(buf, sizeof(buf));
}

/* FIPS 203 section 7.2 modulus check: every 12-bit coefficient of the encoded
 * vector t (first 1152 bytes of the ML-KEM-768 encapsulation key) must be < q.
 * Equivalent to ByteEncode12(ByteDecode12(ek)) == ek. Constant time is not
 * needed (public data).
 */
int xwing_mlkem_pk_check(const uint8_t pk_m[XWING_MLKEM_PK_LEN])
{
	const unsigned int q = 3329;

	for (unsigned int i = 0; i < 1152; i += 3) {
		unsigned int a = pk_m[i] | ((unsigned int)(pk_m[i + 1] & 0x0f) << 8);
		unsigned int b = (pk_m[i + 1] >> 4) | ((unsigned int)pk_m[i + 2] << 4);

		if (a >= q || b >= q) {
			return XWING_ERR_PK_CHECK;
		}
	}
	return XWING_OK;
}

int xwing_encaps_derand(uint8_t ct[XWING_CT_LEN], uint8_t ss[XWING_SS_LEN],
			const uint8_t pk[XWING_PK_LEN], const uint8_t eseed[XWING_ESEED_LEN])
{
	const uint8_t *pk_m = pk;
	const uint8_t *pk_x = &pk[XWING_MLKEM_PK_LEN];
	const uint8_t *ek_x = &eseed[32];
	uint8_t *ct_x = &ct[XWING_MLKEM_CT_LEN];
	uint8_t ss_x[32], ss_m[32];

	if (xwing_mlkem_pk_check(pk_m) != XWING_OK) {
		return XWING_ERR_PK_CHECK;
	}
	x25519_base(ct_x, ek_x);
	x25519(ss_x, ek_x, pk_x);
	xw_mlkem_enc(ct, ss_m, pk_m, eseed);
	xwing_combiner(ss, ss_m, ss_x, ct_x, pk_x);
	xwing_wipe(ss_x, sizeof(ss_x));
	xwing_wipe(ss_m, sizeof(ss_m));
	return XWING_OK;
}

void xwing_decaps_dk(uint8_t ss[XWING_SS_LEN], const uint8_t ct[XWING_CT_LEN],
		     const struct xwing_dk *dk)
{
	const uint8_t *ct_x = &ct[XWING_MLKEM_CT_LEN];
	uint8_t ss_m[32], ss_x[32];

	xw_mlkem_dec(ss_m, ct, dk->sk_m);
	x25519(ss_x, dk->sk_x, ct_x);
	xwing_combiner(ss, ss_m, ss_x, ct_x, &dk->pk[XWING_MLKEM_PK_LEN]);
	xwing_wipe(ss_x, sizeof(ss_x));
	xwing_wipe(ss_m, sizeof(ss_m));
}

void xwing_decaps(uint8_t ss[XWING_SS_LEN], const uint8_t ct[XWING_CT_LEN],
		  const uint8_t seed[XWING_SEED_LEN], struct xwing_dk *scratch)
{
	xwing_expand(scratch, seed);
	xwing_decaps_dk(ss, ct, scratch);
	xwing_wipe(scratch, sizeof(*scratch));
}
