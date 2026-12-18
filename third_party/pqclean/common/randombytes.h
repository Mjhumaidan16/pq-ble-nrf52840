/* pqble: PQClean expects randombytes(). X-Wing only calls the *_derand ML-KEM
 * entry points, so randomness is supplied by the caller; this stub exists only
 * so kem.c/indcpa.c compile. It is defined in xwing_rng.c and traps if reached.
 */
#ifndef PQCLEAN_RANDOMBYTES_H
#define PQCLEAN_RANDOMBYTES_H
#include <stddef.h>
#include <stdint.h>

#define randombytes PQCLEAN_randombytes
int randombytes(uint8_t *output, size_t n);

#endif
