/*
 * ctrl_bench - the industrial-node experiment without the radio.
 * A 1 kHz control loop (common/pqble_ctrl.c) runs while the main thread does the responder's
 * share of one PQ key establishment back to back: X-Wing keygen + decaps (+ ML-DSA-44 sign
 * when CONFIG_PQBLE_AUTH_SIG_*). Ciphertexts are precomputed at boot, so the central's
 * encapsulation is not on this CPU. Each run: crypto window ("hs"), then 500 ms idle window.
 * Output: CSV_W,run,crypto_us and the CSV_L lines from pqble_ctrl_report().
 */
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <cmsis_core.h>
#include "xwing.h"
#include "xwing_x25519.h"
#include "xwing_mlkem.h"
#include "pqble_auth.h"
#include "pqble_ctrl.h"

#define NSEED 4
static uint8_t seeds[NSEED][XWING_SEED_LEN];
static uint8_t cts[NSEED][XWING_CT_LEN];
static uint8_t pk[XWING_PK_LEN];
static struct xwing_dk dk;
static uint8_t ss[XWING_SS_LEN];
#if defined(CONFIG_PQBLE_AUTH_SIG_P) || defined(CONFIG_PQBLE_AUTH_SIG_MUTUAL)
static uint8_t sig[2420];
#endif

int main(void)
{
	uint8_t es[XWING_ESEED_LEN];

	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
	if (xw_x25519_init() != 0 || pqble_auth_init(PQBLE_ROLE_P) != 0) {
		printk("init failed\n");
		return 0;
	}
	printk("ctrl_bench: mlkem=%s x25519=%s auth=%s\n", xw_mlkem_backend(), xw_x25519_backend(),
	       pqble_auth_mode());
	for (int i = 0; i < NSEED; i++) {
		memset(seeds[i], 0x11 * (i + 1), sizeof(seeds[i]));
		memset(es, 0x5a + i, sizeof(es));
		xwing_keygen_derand(pk, &dk, seeds[i]);
		if (xwing_encaps_derand(cts[i], ss, pk, es) != XWING_OK) {
			printk("encaps failed\n");
			return 0;
		}
	}
	xw_x25519_flush();
	if (pqble_ctrl_start() != 0) {
		printk("ctrl start failed\n");
		return 0;
	}
	k_msleep(1000);
	pqble_ctrl_report(0); /* warm-up, discard */
	for (uint32_t r = 1; r <= CONFIG_PQBLE_RUNS; r++) {
		uint8_t th[32];

		pqble_ctrl_hs_active = 1;
		uint32_t t0 = DWT->CYCCNT;

		xwing_keygen_derand(pk, &dk, seeds[r % NSEED]);
		xwing_decaps_dk(ss, cts[r % NSEED], &dk);
#if defined(CONFIG_PQBLE_AUTH_SIG_P) || defined(CONFIG_PQBLE_AUTH_SIG_MUTUAL)
		memcpy(th, ss, 32);
		th[0] ^= (uint8_t)r;
		if (pqble_auth_sign(sig, th, ss) != 0) {
			printk("sign failed\n");
		}
#else
		(void)th;
#endif
		uint32_t cyc = DWT->CYCCNT - t0;

		xw_x25519_flush();
		pqble_ctrl_hs_active = 0;
		k_msleep(500);
		printk("CSV_W,%u,%u\n", r, cyc / 64u);
		pqble_ctrl_report(r);
		k_msleep(100); /* let the loop drain after printing, before the next crypto window */
	}
	printk("=== done ===\n");
	return 0;
}
