/*
 * pqble_instr.h - measurement helpers (Step 9).
 *
 * - DWT cycle counter (64 MHz CPU clock) for compute-bound operations. It stops
 *   while the CPU sleeps, so it is used only around code that never blocks.
 * - Wall-clock intervals use k_cycle_get_32() (RTC1, 32.768 kHz, ~30.5 us resolution).
 * - GPIO markers for PPK2 alignment (nRF52840 DK Arduino header):
 *     P1.08 (D7)  high for the whole handshake (START seen/sent .. confirmation done)
 *     P1.07 (D6)  high while X-Wing / key-derivation code runs
 * - Stack high-water marks of every thread (CONFIG_INIT_STACKS).
 */
#ifndef PQBLE_INSTR_H_
#define PQBLE_INSTR_H_

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>
#include <cmsis_core.h>

#define PQBLE_PIN_HS     8 /* P1.08 */
#define PQBLE_PIN_CRYPTO 7 /* P1.07 */

static const struct device *const pqble_gpio1 = DEVICE_DT_GET(DT_NODELABEL(gpio1));

static inline void pqble_instr_init(void)
{
	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CYCCNT = 0;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
	if (device_is_ready(pqble_gpio1)) {
		gpio_pin_configure(pqble_gpio1, PQBLE_PIN_HS, GPIO_OUTPUT_INACTIVE);
		gpio_pin_configure(pqble_gpio1, PQBLE_PIN_CRYPTO, GPIO_OUTPUT_INACTIVE);
	}
}

static inline uint32_t pqble_cyc(void)
{
	return DWT->CYCCNT;
}

static inline void pqble_mark(int pin, int v)
{
	gpio_pin_set_raw(pqble_gpio1, pin, v);
}

/* wall clock in microseconds from k_cycle_get_32() deltas */
static inline uint32_t pqble_wall(void)
{
	return k_cycle_get_32();
}
static inline uint32_t pqble_wall_us(uint32_t from, uint32_t to)
{
	return (uint32_t)k_cyc_to_us_floor64((uint32_t)(to - from));
}

static inline void pqble_stack_cb(const struct k_thread *t, void *user)
{
	size_t unused = 0;
	const char *name = k_thread_name_get((k_tid_t)t);
	const char *who = user;

	if (k_thread_stack_space_get(t, &unused) == 0) {
		printk("%s STACK,%s,%u,%u\n", who, name ? name : "?", (unsigned)t->stack_info.size,
		       (unsigned)(t->stack_info.size - unused));
	}
}

static inline void pqble_stack_report(const char *who)
{
	printk("%s STACK,thread,size_bytes,max_used_bytes\n", who);
	k_thread_foreach_unlocked(pqble_stack_cb, (void *)who);
}

#endif
