/* ML-KEM-768 backends for X-Wing. See xwing_mlkem.h. */
#include "xwing_mlkem.h"

#include <string.h>

#if defined(CONFIG_XWING_MLKEM_OBERON)
#include <ocrypto_ml_kem768.h>

/* the ocrypto working context (~2.4 KB) lives on the caller's stack and is wiped after use */
static void ctx_wipe(ocrypto_ml_kem768_ctx *c)
{
	volatile uint8_t *p = (volatile uint8_t *)c;

	for (size_t i = 0; i < sizeof(*c); i++) {
		p[i] = 0;
	}
}

void xw_mlkem_keypair(uint8_t pk[1184], uint8_t sk[2400], const uint8_t coins[64])
{
	ocrypto_ml_kem768_ctx c;

	ocrypto_ml_kem768_key_pair(&c, sk, pk, coins, coins + 32);
	ctx_wipe(&c);
}
void xw_mlkem_enc(uint8_t ct[1088], uint8_t ss[32], const uint8_t pk[1184], const uint8_t m[32])
{
	ocrypto_ml_kem768_ctx c;

	ocrypto_ml_kem768_encaps(&c, ss, ct, pk, m);
	ctx_wipe(&c);
}
void xw_mlkem_dec(uint8_t ss[32], const uint8_t ct[1088], const uint8_t sk[2400])
{
	ocrypto_ml_kem768_ctx c;

	ocrypto_ml_kem768_decaps(&c, ss, sk, ct);
	ctx_wipe(&c);
}
const char *xw_mlkem_backend(void) { return "oberon"; }

#else /* PQClean clean */
#include "kem.h"

void xw_mlkem_keypair(uint8_t pk[1184], uint8_t sk[2400], const uint8_t coins[64])
{
	PQCLEAN_MLKEM768_CLEAN_crypto_kem_keypair_derand(pk, sk, coins);
}
void xw_mlkem_enc(uint8_t ct[1088], uint8_t ss[32], const uint8_t pk[1184], const uint8_t m[32])
{
	PQCLEAN_MLKEM768_CLEAN_crypto_kem_enc_derand(ct, ss, pk, m);
}
void xw_mlkem_dec(uint8_t ss[32], const uint8_t ct[1088], const uint8_t sk[2400])
{
	PQCLEAN_MLKEM768_CLEAN_crypto_kem_dec(ss, ct, sk);
}
const char *xw_mlkem_backend(void) { return "pqclean-clean"; }
#endif
