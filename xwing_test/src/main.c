/*
 * X-Wing (draft-connolly-cfrg-xwing-kem-11) test vectors and benchmarks on nRF52840.
 *
 * - Runs the 3 vectors of draft appendix C: keygen from seed, encaps with the
 *   fixed eseed, decaps. Prints PASS/FAIL per check and per vector.
 * - Negative tests: pk_M with a coefficient >= q is rejected; a tampered
 *   ciphertext gives a different shared secret (ML-KEM implicit rejection).
 * - Each operation runs in its own thread on a static stack that is filled
 *   with 0xaa at creation (CONFIG_INIT_STACKS); max stack use = stack size -
 *   untouched bytes, minus the same figure for an empty operation.
 * - Cycle counts come from the DWT cycle counter (CPU at 64 MHz).
 * All buffers are static; the heap is disabled.
 */
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <cmsis_core.h>

#include "xwing.h"
#include "xwing_vectors.h"
#include "kem.h"
#include "fips202.h"
#include "monocypher.h"

#define OP_STACK_SIZE 24576
#define BENCH_ITERS   10
#define CPU_HZ        64000000u

K_THREAD_STACK_DEFINE(op_stack, OP_STACK_SIZE);
static struct k_thread op_thread;

typedef void (*op_fn)(void);
static op_fn cur_op;
static volatile uint32_t op_cycles;

/* static working buffers */
static uint8_t pk[XWING_PK_LEN];
static uint8_t ct[XWING_CT_LEN];
static uint8_t ss_enc[XWING_SS_LEN];
static uint8_t ss_dec[XWING_SS_LEN];
static struct xwing_dk dk;
static struct xwing_dk dk_scratch;
static uint8_t mk_pk[XWING_MLKEM_PK_LEN];
static uint8_t mk_sk[XWING_MLKEM_SK_LEN];
static uint8_t mk_ct[XWING_MLKEM_CT_LEN];
static uint8_t mk_ss[32];
static uint8_t x_out[32];
static uint8_t tmp_ct[XWING_CT_LEN];
static uint8_t tmp_pk[XWING_PK_LEN];
static const struct xwing_vector *cur_v;
static int op_ret;

static void dwt_init(void)
{
	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CYCCNT = 0;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

static void op_entry(void *a, void *b, void *c)
{
	op_fn fn = cur_op;
	uint32_t t0;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	t0 = DWT->CYCCNT;
	fn();
	op_cycles = DWT->CYCCNT - t0;
}

/* Runs fn in a fresh thread; returns cycles, and stack bytes used in *stack_used. */
static uint32_t run_op(op_fn fn, size_t *stack_used)
{
	size_t unused = 0;
	k_tid_t t;

	cur_op = fn;
	t = k_thread_create(&op_thread, op_stack, K_THREAD_STACK_SIZEOF(op_stack), op_entry,
			    NULL, NULL, NULL, K_PRIO_PREEMPT(1), 0, K_NO_WAIT);
	k_thread_join(t, K_FOREVER);
	if (stack_used) {
		k_thread_stack_space_get(t, &unused);
		*stack_used = op_thread.stack_info.size - unused;
	}
	return op_cycles;
}

/* ---- operations ---- */
static void op_empty(void)
{
}
static void op_keygen(void)
{
	xwing_keygen_derand(pk, &dk, cur_v->seed);
}
static void op_encaps(void)
{
	op_ret = xwing_encaps_derand(ct, ss_enc, cur_v->pk, cur_v->eseed);
}
static void op_decaps(void)
{
	xwing_decaps(ss_dec, cur_v->ct, cur_v->seed, &dk_scratch);
}
static void op_decaps_dk(void)
{
	xwing_decaps_dk(ss_dec, cur_v->ct, &dk);
}
static void op_mlkem_keygen(void)
{
	uint8_t coins[64];

	memcpy(coins, cur_v->seed, 32);
	memcpy(&coins[32], cur_v->seed, 32);
	PQCLEAN_MLKEM768_CLEAN_crypto_kem_keypair_derand(mk_pk, mk_sk, coins);
}
static void op_mlkem_encaps(void)
{
	PQCLEAN_MLKEM768_CLEAN_crypto_kem_enc_derand(mk_ct, mk_ss, mk_pk, cur_v->eseed);
}
static void op_mlkem_decaps(void)
{
	PQCLEAN_MLKEM768_CLEAN_crypto_kem_dec(mk_ss, mk_ct, mk_sk);
}
static void op_x25519_base(void)
{
	crypto_x25519_public_key(x_out, cur_v->seed);
}
static void op_x25519(void)
{
	crypto_x25519(x_out, cur_v->seed, &cur_v->pk[XWING_MLKEM_PK_LEN]);
}
static void op_pk_check(void)
{
	op_ret = xwing_mlkem_pk_check(cur_v->pk);
}
static void op_combiner(void)
{
	xwing_combiner(ss_enc, cur_v->ss, cur_v->ss, cur_v->ct, cur_v->pk);
}
static void op_shake_expand(void)
{
	uint8_t out[96];

	shake256(out, sizeof(out), cur_v->seed, 32);
	x_out[0] = out[0];
}
static void op_encaps_badpk(void)
{
	op_ret = xwing_encaps_derand(ct, ss_enc, tmp_pk, cur_v->eseed);
}
static void op_decaps_badct(void)
{
	xwing_decaps(ss_dec, tmp_ct, cur_v->seed, &dk_scratch);
}

/* ---- helpers ---- */
static int check(const char *what, const uint8_t *got, const uint8_t *exp, size_t n)
{
	int ok = memcmp(got, exp, n) == 0;

	printk("  %-28s %s\n", what, ok ? "PASS" : "FAIL");
	if (!ok) {
		for (size_t i = 0; i < n; i++) {
			if (got[i] != exp[i]) {
				printk("    first diff at byte %u: got %02x exp %02x\n", (unsigned)i,
				       got[i], exp[i]);
				break;
			}
		}
	}
	return ok;
}

static void hex8(const char *label, const uint8_t *p)
{
	printk("  %s ", label);
	for (int i = 0; i < 8; i++) {
		printk("%02x", p[i]);
	}
	printk("...\n");
}

struct bench_row {
	const char *name;
	op_fn fn;
};

static size_t base_stack;

static void bench(const struct bench_row *r)
{
	uint32_t cmin = UINT32_MAX, cmax = 0;
	uint64_t csum = 0;
	size_t st_max = 0, st;

	for (int i = 0; i < BENCH_ITERS; i++) {
		uint32_t c = run_op(r->fn, &st);

		cmin = MIN(cmin, c);
		cmax = MAX(cmax, c);
		csum += c;
		st_max = MAX(st_max, st);
	}
	uint32_t cavg = (uint32_t)(csum / BENCH_ITERS);
	/* ms with 3 decimals */
	uint32_t us = (uint32_t)(((uint64_t)cavg * 1000000u) / CPU_HZ);

	printk("BENCH,%s,%u,%u,%u,%u.%03u,%u\n", r->name, cmin, cavg, cmax, us / 1000, us % 1000,
	       (unsigned)(st_max > base_stack ? st_max - base_stack : 0));
}

int main(void)
{
	int all_ok = 1;
	size_t st;

	dwt_init();
	k_msleep(500);
	printk("\n=== X-Wing test vectors: draft-connolly-cfrg-xwing-kem-11 ===\n");
	printk("ML-KEM-768: PQClean clean @0586a824 | X25519: Monocypher 4.0.3 | SHA3: PQClean fips202 (no heap)\n");
	printk("CPU %u Hz, DWT cycle counter, op stack %u B, optimisation %s\n", CPU_HZ,
	       OP_STACK_SIZE, IS_ENABLED(CONFIG_SPEED_OPTIMIZATIONS) ? "-O2" :
	       IS_ENABLED(CONFIG_SIZE_OPTIMIZATIONS) ? "-Os" : "other");

	run_op(op_empty, &base_stack);
	printk("baseline stack (empty op thread): %u B\n", (unsigned)base_stack);

	for (int v = 0; v < XWING_NUM_VECTORS; v++) {
		int ok = 1;
		uint32_t ck, ce, cd;
		size_t sk_, se, sd;

		cur_v = &xwing_vectors[v];
		printk("\n-- vector %d --\n", v);

		ck = run_op(op_keygen, &sk_);
		ok &= check("keygen: pk", pk, cur_v->pk, XWING_PK_LEN);

		ce = run_op(op_encaps, &se);
		ok &= (op_ret == XWING_OK);
		ok &= check("encaps: ct", ct, cur_v->ct, XWING_CT_LEN);
		ok &= check("encaps: ss", ss_enc, cur_v->ss, XWING_SS_LEN);

		cd = run_op(op_decaps, &sd);
		ok &= check("decaps: ss", ss_dec, cur_v->ss, XWING_SS_LEN);

		run_op(op_decaps_dk, NULL);
		ok &= check("decaps (expanded key): ss", ss_dec, cur_v->ss, XWING_SS_LEN);

		hex8("ss =", cur_v->ss);
		printk("  cycles keygen %u encaps %u decaps %u\n", ck, ce, cd);
		printk("  stack  keygen %u encaps %u decaps %u B\n",
		       (unsigned)(sk_ - base_stack), (unsigned)(se - base_stack),
		       (unsigned)(sd - base_stack));
		printk("VECTOR %d: %s\n", v, ok ? "PASS" : "FAIL");
		all_ok &= ok;
	}

	/* negative tests */
	printk("\n-- negative tests --\n");
	cur_v = &xwing_vectors[0];
	memcpy(tmp_pk, cur_v->pk, XWING_PK_LEN);
	tmp_pk[0] = 0xff;
	tmp_pk[1] |= 0x0f; /* first coefficient = 0xfff >= q */
	run_op(op_encaps_badpk, NULL);
	{
		int ok = (op_ret == XWING_ERR_PK_CHECK);

		printk("  %-28s %s\n", "encaps rejects pk_M coef>=q", ok ? "PASS" : "FAIL");
		all_ok &= ok;
	}
	memcpy(tmp_ct, cur_v->ct, XWING_CT_LEN);
	tmp_ct[100] ^= 0x01;
	run_op(op_decaps_badct, NULL);
	{
		int ok = memcmp(ss_dec, cur_v->ss, XWING_SS_LEN) != 0;

		printk("  %-28s %s\n", "tampered ct_M -> other ss", ok ? "PASS" : "FAIL");
		all_ok &= ok;
	}
	memcpy(tmp_ct, cur_v->ct, XWING_CT_LEN);
	tmp_ct[XWING_CT_LEN - 1] ^= 0x01;
	run_op(op_decaps_badct, NULL);
	{
		int ok = memcmp(ss_dec, cur_v->ss, XWING_SS_LEN) != 0;

		printk("  %-28s %s\n", "tampered ct_X -> other ss", ok ? "PASS" : "FAIL");
		all_ok &= ok;
	}

	/* benchmarks on vector 0 */
	printk("\n-- benchmark, %d iterations each, vector 0 --\n", BENCH_ITERS);
	printk("BENCH,op,cycles_min,cycles_avg,cycles_max,ms_avg,stack_bytes\n");
	cur_v = &xwing_vectors[0];
	run_op(op_mlkem_keygen, &st); /* make mk_pk/mk_sk/mk_ct valid */
	run_op(op_mlkem_encaps, &st);
	static const struct bench_row rows[] = {
		{"xwing_keygen", op_keygen},
		{"xwing_encaps", op_encaps},
		{"xwing_decaps", op_decaps},
		{"xwing_decaps_expanded", op_decaps_dk},
		{"mlkem768_keygen", op_mlkem_keygen},
		{"mlkem768_encaps", op_mlkem_encaps},
		{"mlkem768_decaps", op_mlkem_decaps},
		{"x25519_base", op_x25519_base},
		{"x25519", op_x25519},
		{"mlkem_pk_check", op_pk_check},
		{"shake256_expand96", op_shake_expand},
		{"sha3_256_combiner", op_combiner},
	};
	for (size_t i = 0; i < ARRAY_SIZE(rows); i++) {
		bench(&rows[i]);
	}

	printk("\nstatic RAM: struct xwing_dk %u B, pk %u B, ct %u B\n",
	       (unsigned)sizeof(struct xwing_dk), XWING_PK_LEN, XWING_CT_LEN);
	printk("\nRESULT: %s\n", all_ok ? "ALL PASS" : "FAILURES");
	printk("=== done ===\n");
	return 0;
}
