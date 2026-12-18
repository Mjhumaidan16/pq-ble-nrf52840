/*
 * X-Wing hybrid KEM (X25519 + ML-KEM-768), draft-connolly-cfrg-xwing-kem-11.
 *
 * Building blocks (all software, no CryptoCell, no heap):
 *   ML-KEM-768  PQClean ml-kem-768/clean @ 0586a824
 *   SHAKE256 / SHA3-256  PQClean common/fips202 (patched to keep state inline)
 *   X25519      Monocypher 4.0.3
 */
#ifndef XWING_H_
#define XWING_H_

#include <stdint.h>

#define XWING_SEED_LEN  32   /* decapsulation key (sk) */
#define XWING_PK_LEN    1216 /* pk_M (1184) || pk_X (32) */
#define XWING_CT_LEN    1120 /* ct_M (1088) || ct_X (32) */
#define XWING_SS_LEN    32
#define XWING_ESEED_LEN 64

#define XWING_MLKEM_PK_LEN 1184
#define XWING_MLKEM_SK_LEN 2400
#define XWING_MLKEM_CT_LEN 1088

/* Expanded decapsulation key (draft section 5.5.1 "keeping expanded key around"). */
struct xwing_dk {
	uint8_t sk_m[XWING_MLKEM_SK_LEN];
	uint8_t sk_x[32];
	uint8_t pk[XWING_PK_LEN]; /* pk_M || pk_X */
};

#define XWING_OK          0
#define XWING_ERR_PK_CHECK -1 /* ML-KEM encapsulation key check (FIPS 203 7.2) failed */

/* expandDecapsulationKey(sk): fills dk (sk_M, sk_X, pk_M, pk_X). */
void xwing_expand(struct xwing_dk *dk, const uint8_t seed[XWING_SEED_LEN]);

/* GenerateKeyPairDerand(sk): pk = pk_M || pk_X; dk keeps the expanded key. */
void xwing_keygen_derand(uint8_t pk[XWING_PK_LEN], struct xwing_dk *dk,
			 const uint8_t seed[XWING_SEED_LEN]);

/* EncapsulateDerand(pk, eseed). Returns XWING_ERR_PK_CHECK if pk_M fails the check. */
int xwing_encaps_derand(uint8_t ct[XWING_CT_LEN], uint8_t ss[XWING_SS_LEN],
			const uint8_t pk[XWING_PK_LEN], const uint8_t eseed[XWING_ESEED_LEN]);

/* Decapsulate(ct, sk) exactly as specified: re-expands sk into *scratch first. */
void xwing_decaps(uint8_t ss[XWING_SS_LEN], const uint8_t ct[XWING_CT_LEN],
		  const uint8_t seed[XWING_SEED_LEN], struct xwing_dk *scratch);

/* Decapsulate with an already expanded key (section 5.5.1). */
void xwing_decaps_dk(uint8_t ss[XWING_SS_LEN], const uint8_t ct[XWING_CT_LEN],
		     const struct xwing_dk *dk);

/* Exposed for component timing. */
int xwing_mlkem_pk_check(const uint8_t pk_m[XWING_MLKEM_PK_LEN]);
void xwing_combiner(uint8_t ss[XWING_SS_LEN], const uint8_t ss_m[32], const uint8_t ss_x[32],
		    const uint8_t ct_x[32], const uint8_t pk_x[32]);

void xwing_wipe(void *p, unsigned int n);

#endif /* XWING_H_ */
