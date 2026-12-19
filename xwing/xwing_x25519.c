/* X25519 backends for X-Wing. See xwing_x25519.h. */
#include "xwing_x25519.h"

#include <string.h>
#include <zephyr/kernel.h>

#if defined(CONFIG_XWING_X25519_OBERON)
#include <ocrypto_curve25519.h>

int xw_x25519_init(void) { return 0; }
int xw_x25519(uint8_t out[32], const uint8_t k[32], const uint8_t u[32])
{
	ocrypto_curve25519_scalarmult(out, k, u);
	return 0;
}
int xw_x25519_base(uint8_t out[32], const uint8_t k[32])
{
	ocrypto_curve25519_scalarmult_base(out, k);
	return 0;
}
const char *xw_x25519_backend(void) { return "oberon"; }
void xw_x25519_flush(void) {}

#elif defined(CONFIG_XWING_X25519_CC3XX)
#include <psa/crypto.h>

int xw_x25519_last_status; /* last PSA status, for diagnostics */

/*
 * psa_import_key() of a Montgomery private key makes the CC3XX driver compute the public key
 * (one scalar multiplication). So one imported key is cached: X-Wing always uses the same
 * scalar twice in a row (keygen pk_X then decaps on the responder; ephemeral pk then shared
 * secret on the initiator), and the second use then costs only the agreement. The cache holds
 * a copy of the scalar for comparison; xw_x25519_flush() destroys the key and wipes the copy.
 */
static psa_key_id_t cached_id;
static uint8_t cached_k[32];
static int cached_valid;

int xw_x25519_init(void)
{
	return psa_crypto_init() == PSA_SUCCESS ? 0 : -1;
}

void xw_x25519_flush(void)
{
	if (cached_valid) {
		psa_destroy_key(cached_id);
	}
	cached_valid = 0;
	memset(cached_k, 0, sizeof(cached_k));
	__asm__ volatile("" ::: "memory");
}

static int same_scalar(const uint8_t k[32])
{
	uint8_t d = 0;

	for (int i = 0; i < 32; i++) {
		d |= (uint8_t)(k[i] ^ cached_k[i]);
	}
	return d == 0;
}

static int get_key(const uint8_t k[32], psa_key_id_t *id)
{
	psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
	psa_status_t st;

	if (cached_valid && same_scalar(k)) {
		*id = cached_id;
		return 0;
	}
	xw_x25519_flush();
	psa_set_key_type(&attr, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_MONTGOMERY));
	psa_set_key_bits(&attr, 255);
	psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_DERIVE | PSA_KEY_USAGE_EXPORT);
	psa_set_key_algorithm(&attr, PSA_ALG_ECDH);
	psa_set_key_lifetime(&attr, PSA_KEY_LIFETIME_VOLATILE);
	st = psa_import_key(&attr, k, 32, &cached_id);
	if (st != PSA_SUCCESS) {
		xw_x25519_last_status = 1000 + (int)st;
		return -1;
	}
	memcpy(cached_k, k, 32);
	cached_valid = 1;
	*id = cached_id;
	return 0;
}

int xw_x25519(uint8_t out[32], const uint8_t k[32], const uint8_t u[32])
{
	psa_key_id_t id;
	size_t olen = 0;
	psa_status_t st;

	if (get_key(k, &id) != 0) {
		return -1;
	}
	st = psa_raw_key_agreement(PSA_ALG_ECDH, id, u, 32, out, 32, &olen);
	xw_x25519_last_status = (int)st;
	return (st == PSA_SUCCESS && olen == 32) ? 0 : -2;
}

/* X25519(k, 9) is the public key the driver already computed on import. */
int xw_x25519_base(uint8_t out[32], const uint8_t k[32])
{
	psa_key_id_t id;
	size_t olen = 0;
	psa_status_t st;

	if (get_key(k, &id) != 0) {
		return -1;
	}
	st = psa_export_public_key(id, out, 32, &olen);
	xw_x25519_last_status = (int)st;
	return (st == PSA_SUCCESS && olen == 32) ? 0 : -2;
}
const char *xw_x25519_backend(void) { return "cc310"; }

#else /* Monocypher (default) */
#include "monocypher.h"

int xw_x25519_init(void) { return 0; }
int xw_x25519(uint8_t out[32], const uint8_t k[32], const uint8_t u[32])
{
	crypto_x25519(out, k, u);
	return 0;
}
int xw_x25519_base(uint8_t out[32], const uint8_t k[32])
{
	crypto_x25519_public_key(out, k);
	return 0;
}
const char *xw_x25519_backend(void) { return "monocypher"; }
void xw_x25519_flush(void) {}
#endif
