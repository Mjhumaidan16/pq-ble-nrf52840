/*
 * auth_bench: cost of the peer-authentication primitives on the nRF52840 (64 MHz Cortex-M4F).
 *  - ML-DSA-44 (FIPS 204) from nrf_oberon: keygen, sign and verify, in its three memory
 *    variants (s = small, m = medium, f = fast). Signing has a rejection loop, so it is run
 *    on N distinct 32-byte messages (the size of the handshake transcript hash) and the
 *    distribution is printed.
 *  - HMAC-SHA3-256 over 32 B (one extra call per side is the whole cost of the PSK mode).
 * Working contexts are static, so the stack column is the stack on top of the context.
 */
#include <string.h>
#include <stdlib.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <cmsis_core.h>
#include <ocrypto_ml_dsa44.h>
#include "fips202.h"
#include "pqble_hs.h"

#define OP_STACK_SIZE 24576
#define N_SIGN        100
#define N_OTHER       20
#define CPU_HZ        64000000u

K_THREAD_STACK_DEFINE(op_stack, OP_STACK_SIZE);
static struct k_thread op_thread;
typedef void (*op_fn)(void);
static op_fn cur_op;
static volatile uint32_t op_cycles;

static ocrypto_ml_dsa44_ctx_s ctx_s;
static ocrypto_ml_dsa44_ctx_m ctx_m;
static ocrypto_ml_dsa44_ctx_f ctx_f;
static uint8_t sk[ocrypto_ml_dsa44_SK_SIZE];
static uint8_t pk[ocrypto_ml_dsa44_PK_SIZE];
static uint8_t sig[ocrypto_ml_dsa44_SIG_SIZE];
static uint8_t sig_ref[ocrypto_ml_dsa44_SIG_SIZE];
static uint8_t msg[32], rnd[32], zeta[32], hout[32];
static const uint8_t ctxstr[] = "pqble-v1 auth";
static int op_ret;
static uint32_t samples[N_SIGN];

static void dwt_init(void)
{
	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CYCCNT = 0;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}
static void op_entry(void *a, void *b, void *c)
{
	uint32_t t0 = DWT->CYCCNT;

	cur_op();
	op_cycles = DWT->CYCCNT - t0;
}
static uint32_t run_op(op_fn fn, size_t *stack_used)
{
	size_t unused = 0;
	k_tid_t t;

	cur_op = fn;
	t = k_thread_create(&op_thread, op_stack, K_THREAD_STACK_SIZEOF(op_stack), op_entry, NULL,
			    NULL, NULL, K_PRIO_PREEMPT(1), 0, K_NO_WAIT);
	k_thread_join(t, K_FOREVER);
	k_thread_stack_space_get(t, &unused);
	*stack_used = op_thread.stack_info.size - unused;
	return op_cycles;
}

static void op_empty(void) {}
static void op_keygen_s(void) { op_ret = ocrypto_ml_dsa44_key_pair_s(&ctx_s, sk, pk, zeta); }
static void op_keygen_m(void) { op_ret = ocrypto_ml_dsa44_key_pair_m(&ctx_m, sk, pk, zeta); }
static void op_sign_s(void)
{
	op_ret = ocrypto_ml_dsa44_sign_s(&ctx_s, sig, msg, 32, ctxstr, sizeof(ctxstr) - 1, sk, rnd);
}
static void op_sign_m(void)
{
	op_ret = ocrypto_ml_dsa44_sign_m(&ctx_m, sig, msg, 32, ctxstr, sizeof(ctxstr) - 1, sk, rnd);
}
static void op_sign_f(void)
{
	op_ret = ocrypto_ml_dsa44_sign_f(&ctx_f, sig, msg, 32, ctxstr, sizeof(ctxstr) - 1, sk, rnd);
}
static void op_verify_s(void)
{
	op_ret = ocrypto_ml_dsa44_verify_s(&ctx_s, sig, msg, 32, ctxstr, sizeof(ctxstr) - 1, pk);
}
static void op_verify_m(void)
{
	op_ret = ocrypto_ml_dsa44_verify_m(&ctx_m, sig, msg, 32, ctxstr, sizeof(ctxstr) - 1, pk);
}
static void op_hmac(void)
{
	pqble_hmac_sha3_256(hout, rnd, 32, (const uint8_t *)"pqble-v1 psk", 12, msg, 32);
}

static int cmp_u32(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;

	return x < y ? -1 : x > y;
}

static size_t base_stack;

/* per iteration i: msg = SHAKE256("msg"||i), rnd = SHAKE256("rnd"||i) */
static void set_inputs(int i)
{
	uint8_t in[4] = {'m', (uint8_t)i, (uint8_t)(i >> 8), 0};

	shake256(msg, 32, in, 4);
	in[0] = 'r';
	shake256(rnd, 32, in, 4);
}

static int bench(const char *name, op_fn fn, int n, int vary, int must_ok)
{
	size_t st, st_max = 0;
	uint64_t sum = 0;
	int fails = 0;

	for (int i = 0; i < n; i++) {
		if (vary) {
			set_inputs(i);
		}
		samples[i] = run_op(fn, &st);
		if (must_ok && op_ret != 0) {
			fails++;
		}
		sum += samples[i];
		st_max = MAX(st_max, st);
	}
	if (vary && n == N_SIGN && strncmp(name, "mldsa44_sign", 12) == 0) {
		printk("SAMPLES,%s", name);
		for (int i = 0; i < n; i++) {
			printk(",%u", samples[i]);
		}
		printk("\n");
	}
	qsort(samples, n, sizeof(samples[0]), cmp_u32);
	uint32_t avg = (uint32_t)(sum / n);
	uint32_t med = samples[n / 2], p95 = samples[(n * 95) / 100 - (n * 95 % 100 == 0)];
	uint32_t us = (uint32_t)(((uint64_t)avg * 1000000u) / CPU_HZ);

	printk("BENCH,%s,%d,%u,%u,%u,%u,%u,%u.%03u,%u,%d\n", name, n, samples[0], avg, med, p95,
	       samples[n - 1], us / 1000, us % 1000,
	       (unsigned)(st_max > base_stack ? st_max - base_stack : 0), fails);
	return fails;
}

int main(void)
{
	size_t st;
	int bad = 0;

	dwt_init();
	k_msleep(500);
	printk("\n=== auth_bench: ML-DSA-44 (nrf_oberon) and HMAC-SHA3-256, 64 MHz ===\n");
	printk("ctx bytes: s %u, m %u, f %u | pk %u sk %u sig %u\n", (unsigned)sizeof(ctx_s),
	       (unsigned)sizeof(ctx_m), (unsigned)sizeof(ctx_f), ocrypto_ml_dsa44_PK_SIZE,
	       ocrypto_ml_dsa44_SK_SIZE, ocrypto_ml_dsa44_SIG_SIZE);
	run_op(op_empty, &base_stack);
	shake256(zeta, 32, (const uint8_t *)"pqble test identity P", 21);

	/* correctness: all variants agree (deterministic signing), verify accepts, rejects tampering */
	op_keygen_m();
	bad |= op_ret != 0;
	set_inputs(7);
	ocrypto_ml_dsa44_sign_m(&ctx_m, sig_ref, msg, 32, ctxstr, sizeof(ctxstr) - 1, sk, NULL);
	ocrypto_ml_dsa44_sign_s(&ctx_s, sig, msg, 32, ctxstr, sizeof(ctxstr) - 1, sk, NULL);
	bad |= memcmp(sig, sig_ref, sizeof(sig)) != 0;
	ocrypto_ml_dsa44_sign_f(&ctx_f, sig, msg, 32, ctxstr, sizeof(ctxstr) - 1, sk, NULL);
	bad |= memcmp(sig, sig_ref, sizeof(sig)) != 0;
	bad |= ocrypto_ml_dsa44_verify_m(&ctx_m, sig, msg, 32, ctxstr, sizeof(ctxstr) - 1, pk) != 0;
	bad |= ocrypto_ml_dsa44_verify_s(&ctx_s, sig, msg, 32, ctxstr, sizeof(ctxstr) - 1, pk) != 0;
	sig[100] ^= 1;
	bad |= ocrypto_ml_dsa44_verify_m(&ctx_m, sig, msg, 32, ctxstr, sizeof(ctxstr) - 1, pk) == 0;
	sig[100] ^= 1;
	msg[0] ^= 1;
	bad |= ocrypto_ml_dsa44_verify_m(&ctx_m, sig, msg, 32, ctxstr, sizeof(ctxstr) - 1, pk) == 0;
	printk("  s/m/f deterministic sigs equal, verify ok, tamper rejected: %s\n",
	       bad ? "FAIL" : "PASS");

	printk("\nBENCH,op,n,cyc_min,cyc_avg,cyc_med,cyc_p95,cyc_max,ms_avg,stack_bytes,fails\n");
	bench("mldsa44_keygen_s", op_keygen_s, N_OTHER, 0, 1);
	bench("mldsa44_keygen_m", op_keygen_m, N_OTHER, 0, 1);
	bench("mldsa44_sign_s", op_sign_s, N_SIGN, 1, 1);
	bench("mldsa44_sign_m", op_sign_m, N_SIGN, 1, 1);
	bench("mldsa44_sign_f", op_sign_f, N_SIGN, 1, 1);
	/* verify a fresh valid signature each time */
	{
		static uint32_t vs[N_OTHER], vm[N_OTHER];
		size_t smax = 0, mmax = 0;
		int vf = 0;

		for (int i = 0; i < N_OTHER; i++) {
			set_inputs(1000 + i);
			op_sign_m();
			vs[i] = run_op(op_verify_s, &st);
			vf += op_ret != 0;
			smax = MAX(smax, st);
			vm[i] = run_op(op_verify_m, &st);
			vf += op_ret != 0;
			mmax = MAX(mmax, st);
		}
		for (int k = 0; k < 2; k++) {
			uint32_t *v = k ? vm : vs;
			uint64_t sum = 0;

			for (int i = 0; i < N_OTHER; i++) {
				sum += v[i];
			}
			qsort(v, N_OTHER, sizeof(v[0]), cmp_u32);
			uint32_t avg = (uint32_t)(sum / N_OTHER);
			uint32_t us = (uint32_t)(((uint64_t)avg * 1000000u) / CPU_HZ);
			size_t sm = k ? mmax : smax;

			printk("BENCH,%s,%d,%u,%u,%u,%u,%u,%u.%03u,%u,%d\n",
			       k ? "mldsa44_verify_m" : "mldsa44_verify_s", N_OTHER, v[0], avg,
			       v[N_OTHER / 2], v[N_OTHER - 1], v[N_OTHER - 1], us / 1000, us % 1000,
			       (unsigned)(sm > base_stack ? sm - base_stack : 0), vf);
		}
		bad |= vf != 0;
	}
	bench("hmac_sha3_256_32B", op_hmac, N_OTHER, 0, 0);

	printk("\nRESULT: %s\n=== done ===\n", bad ? "FAILURES" : "ALL PASS");
	return 0;
}
