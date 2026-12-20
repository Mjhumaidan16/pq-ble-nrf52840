/*
 * pqble_ctrl.c - periodic control-loop workload for the "industrial node" experiment.
 *
 * A k_timer releases the control task every period (CONFIG_PQBLE_CTRL_HZ). Each release:
 *   - the timer ISR advances a simulated first-order plant by one period, using the actuator
 *     value currently held (zero-order hold), and records the release time (DWT cycles);
 *   - the control thread wakes, reads the plant output ("sensor"), runs a PID step, and then
 *     a fixed amount of extra compute (filters, diagnostics) sized at boot so that one tick
 *     takes CONFIG_PQBLE_CTRL_LOAD_PCT % of the period when nothing else runs;
 *   - it writes the new actuator value. A tick misses its deadline if it completes more
 *     than one period after its release, or if a release finds the previous tick unfinished.
 * Statistics are kept separately for ticks released inside a handshake (pqble_ctrl_hs_active)
 * and outside, and printed per handshake as CSV_L lines.
 * P1.06 is high while the control task computes (optional PPK2 logic D2).
 */
#include "pqble_ctrl.h"

#include <string.h>
#include <math.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>
#include <cmsis_core.h>

#define CPU_HZ        64000000u
#define PERIOD_US     (1000000u / CONFIG_PQBLE_CTRL_HZ)
#define PERIOD_CYC    (CPU_HZ / CONFIG_PQBLE_CTRL_HZ)
#define HIST_BIN_US   25u
#define HIST_BINS     512u /* response-time histogram up to 12.8 ms, last bin = overflow */

#if defined(CONFIG_PQBLE_CTRL_PRIO_HIGH)
#define CTRL_PRIO K_PRIO_COOP(1) /* above main (crypto, prio 0) and the BT host threads */
#else
#define CTRL_PRIO 0 /* same as main: without time slicing it waits for crypto to yield */
#endif

volatile int pqble_ctrl_hs_active;

static const struct gpio_dt_spec ctrl_pin = {
	.port = DEVICE_DT_GET(DT_NODELABEL(gpio1)), .pin = 6, .dt_flags = GPIO_ACTIVE_HIGH};

K_SEM_DEFINE(tick_sem, 0, 1000);
K_THREAD_STACK_DEFINE(ctrl_stack, 2048);
static struct k_thread ctrl_thread;
static struct k_timer ctrl_timer;

/* plant: tau dy/dt = K u - y; setpoint square wave 0 / 1, 2 s period */
#define PLANT_TAU 0.05f
#define PLANT_K   1.0f
static volatile float plant_y, act_u, setpoint;
/* release ring: large enough to hold every release during the longest starvation (1 s) */
#define RING 1024u
static volatile uint32_t release_cyc[RING];
static volatile uint32_t releases, completions;
static volatile uint8_t release_in_hs[RING];
static uint32_t prev_end;

struct win {
	uint32_t ticks, misses, overruns;
	uint32_t lat_max_us, resp_max_us, gap_max_us, periods;
	uint64_t resp_sum_us;
	float iae; /* integral of |setpoint - y| over the window, s */
	uint16_t hist[HIST_BINS];
};
static struct win w_hs, w_idle, w_skip; /* skip: report printing, not counted */
static uint32_t extra_iters;

static void timer_isr(struct k_timer *t)
{
	const float dt = 1.0f / CONFIG_PQBLE_CTRL_HZ;
	uint32_t n = releases;
	uint32_t ms = k_uptime_get_32();
	float sp = ((ms / 1000u) & 1u) ? 1.0f : 0.0f;
	float e;

	ARG_UNUSED(t);
	plant_y += dt * (PLANT_K * act_u - plant_y) / PLANT_TAU;
	setpoint = sp;
	e = sp - plant_y;
	if (pqble_ctrl_hs_active == 1) {
		w_hs.iae += fabsf(e) * dt;
		w_hs.periods++;
	} else if (pqble_ctrl_hs_active == 0) {
		w_idle.iae += fabsf(e) * dt;
		w_idle.periods++;
	}
	release_cyc[n % RING] = DWT->CYCCNT;
	release_in_hs[n % RING] = (uint8_t)pqble_ctrl_hs_active;
	releases = n + 1;
	k_sem_give(&tick_sem);
}

/* PID with anti-windup, then a fixed block of filter work (the configurable load) */
static float integ, prev_e;
static volatile float sink;

static float control_step(float y, float sp)
{
	const float kp = 2.0f, ki = 20.0f, kd = 0.005f, dt = 1.0f / CONFIG_PQBLE_CTRL_HZ;
	float e = sp - y;
	float u;

	integ += e * dt;
	integ = CLAMP(integ, -1.0f, 1.0f);
	u = kp * e + ki * integ + kd * (e - prev_e) / dt;
	prev_e = e;
	return CLAMP(u, -2.0f, 3.0f);
}

static void extra_work(uint32_t iters)
{
	/* biquad low-pass over a synthetic signal, stands in for filtering/diagnostics */
	float x1 = 0, x2 = 0, y1 = 0, y2 = 0, x = 0.3f;

	for (uint32_t i = 0; i < iters; i++) {
		x = x * 0.999f + 0.001f;
		float y = 0.067f * x + 0.135f * x1 + 0.067f * x2 + 1.143f * y1 - 0.413f * y2;

		x2 = x1;
		x1 = x;
		y2 = y1;
		y1 = y;
	}
	sink = y1;
}

static void win_add(struct win *w, uint32_t lat_us, uint32_t resp_us, int miss)
{
	w->ticks++;
	w->misses += miss;
	w->lat_max_us = MAX(w->lat_max_us, lat_us);
	w->resp_max_us = MAX(w->resp_max_us, resp_us);
	w->resp_sum_us += resp_us;
	w->hist[MIN(resp_us / HIST_BIN_US, HIST_BINS - 1)]++;
}

static void ctrl_entry(void *a, void *b, void *c)
{
	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	for (;;) {
		k_sem_take(&tick_sem, K_FOREVER);
		uint32_t idx = completions;
		uint32_t start = DWT->CYCCNT;
		uint32_t rel = release_cyc[idx % RING];
		int in_hs = release_in_hs[idx % RING];
		/* releases that piled up while we were blocked: those ticks are lost */
		int overrun = (releases - idx) > 1;

		gpio_pin_set_dt(&ctrl_pin, 1);
		float u = control_step(plant_y, setpoint);

		extra_work(extra_iters);
		act_u = u;
		gpio_pin_set_dt(&ctrl_pin, 0);
		uint32_t end = DWT->CYCCNT;
		uint32_t lat_us = (start - rel) / (CPU_HZ / 1000000u);
		uint32_t resp_us = (end - rel) / (CPU_HZ / 1000000u);
		int miss = resp_us > PERIOD_US;
		uint32_t gap_us = (end - prev_end) / (CPU_HZ / 1000000u);
		struct win *w = in_hs == 1 ? &w_hs : in_hs == 0 ? &w_idle : &w_skip;

		prev_end = end;
		win_add(w, lat_us, resp_us, miss);
		w->gap_max_us = MAX(w->gap_max_us, gap_us);
		if (overrun) {
			/* skip the stale releases; each counts as a missed deadline */
			uint32_t last = releases;

			/* each lost release is booked to the window it was released in */
			for (uint32_t j = idx + 1; j != last; j++) {
				uint8_t r = release_in_hs[j % RING];
				struct win *wl = r == 1 ? &w_hs : r == 0 ? &w_idle : &w_skip;

				wl->overruns++;
				wl->misses++;
			}
			k_sem_reset(&tick_sem);
			completions = last;
		} else {
			completions = idx + 1;
		}
	}
}

static uint32_t calibrate(void)
{
	/* iterations of extra_work per tick for the target load, measured with nothing else running */
	uint32_t t0 = DWT->CYCCNT;

	extra_work(10000);
	uint32_t per = (DWT->CYCCNT - t0) / 10000u;
	uint32_t target = (uint32_t)((uint64_t)PERIOD_CYC * CONFIG_PQBLE_CTRL_LOAD_PCT / 100u);

	return per ? target / per : 0;
}

static uint32_t pct(const struct win *w, uint32_t q)
{
	uint32_t need = (uint32_t)(((uint64_t)w->ticks * q + 999u) / 1000u), acc = 0;

	for (uint32_t i = 0; i < HIST_BINS; i++) {
		acc += w->hist[i];
		if (acc >= need && need) {
			return (i + 1) * HIST_BIN_US;
		}
	}
	return 0;
}

void pqble_ctrl_report(uint32_t run)
{
	int prev = pqble_ctrl_hs_active;
	pqble_ctrl_hs_active = 2;
	unsigned int key = irq_lock();
	struct win h = w_hs, i = w_idle;

	memset(&w_hs, 0, sizeof(w_hs));
	memset(&w_idle, 0, sizeof(w_idle));
	memset(&w_skip, 0, sizeof(w_skip));
	irq_unlock(key);

	for (int k = 0; k < 2; k++) {
		const struct win *w = k ? &i : &h;

		/* CSV_L,run,window,ticks,misses,overruns,lat_max_us,resp_mean_us,resp_p99_us,resp_p999_us,resp_max_us,iae_per_s_x1e6,gap_max_us,periods */
		printk("CSV_L,%u,%s,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n", run, k ? "idle" : "hs", w->ticks,
		       w->misses, w->overruns, w->lat_max_us,
		       w->ticks ? (uint32_t)(w->resp_sum_us / w->ticks) : 0, pct(w, 990), pct(w, 999),
		       w->resp_max_us,
		       w->periods ? (uint32_t)(w->iae * 1e6f * CONFIG_PQBLE_CTRL_HZ / w->periods) : 0,
		       w->gap_max_us, w->periods);
	}
	pqble_ctrl_hs_active = prev;
}

int pqble_ctrl_start(void)
{
	if (!gpio_is_ready_dt(&ctrl_pin) || gpio_pin_configure_dt(&ctrl_pin, GPIO_OUTPUT_INACTIVE)) {
		return -1;
	}
	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
	extra_iters = calibrate();
	printk("CTRL hz=%d load=%d%% prio=%s iters=%u period_us=%u\n", CONFIG_PQBLE_CTRL_HZ,
	       CONFIG_PQBLE_CTRL_LOAD_PCT,
	       IS_ENABLED(CONFIG_PQBLE_CTRL_PRIO_HIGH) ? "high" :
	       (CONFIG_TIMESLICE_SIZE > 0) ? "equal+slice" : "equal",
	       extra_iters, PERIOD_US);
	k_thread_create(&ctrl_thread, ctrl_stack, K_THREAD_STACK_SIZEOF(ctrl_stack), ctrl_entry,
			NULL, NULL, NULL, CTRL_PRIO, 0, K_NO_WAIT);
	k_thread_name_set(&ctrl_thread, "ctrl");
	k_timer_init(&ctrl_timer, timer_isr, NULL);
	k_timer_start(&ctrl_timer, K_USEC(PERIOD_US), K_USEC(PERIOD_US));
	return 0;
}
