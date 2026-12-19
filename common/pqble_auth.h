/*
 * pqble_auth.h - peer authentication on top of the X-Wing handshake (CONFIG_PQBLE_AUTH_*).
 *
 * PSK:   ss' = HMAC-SHA3-256(psk, "pqble-v1 psk" || ss); the key schedule then runs on ss',
 *        so the existing confirmation tags authenticate both sides. No extra messages.
 * SIG_*: sig_X = ML-DSA-44.Sign(sk_X, TH, ctx = "pqble-v1 auth-P" or "pqble-v1 auth-C"),
 *        hedged (32 fresh random bytes per signature). It is sent as tag || sig in the
 *        confirmation message, and the receiver verifies it against the pinned public key
 *        before checking the tag. TH covers START, PK and CT, so the signature binds the
 *        ephemeral X-Wing key, the ciphertext and the run id.
 * Provisioning is simulated: each identity's ML-DSA key is derived at boot from a fixed seed
 * (SHAKE256("pqble test identity P"/"C")). Real devices would store sk and the peer's pk.
 */
#ifndef PQBLE_AUTH_H_
#define PQBLE_AUTH_H_

#include <stdint.h>
#include <stddef.h>

enum pqble_role { PQBLE_ROLE_P = 0, PQBLE_ROLE_C = 1 };

/* Boot-time provisioning (keygen of own key and of the peer's public key). 0 on success. */
int pqble_auth_init(enum pqble_role self);
/* PSK mode: replaces ss with HMAC(psk, "pqble-v1 psk" || ss). */
void pqble_auth_psk_mix(uint8_t ss[32]);
/* Signs th with our identity key. rnd: 32 fresh random bytes. 0 on success. */
int pqble_auth_sign(uint8_t *sig, const uint8_t th[32], const uint8_t rnd[32]);
/* Verifies the peer's signature on th. 0 if valid. */
int pqble_auth_verify(const uint8_t *sig, const uint8_t th[32]);
const char *pqble_auth_mode(void);

#endif
