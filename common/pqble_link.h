/*
 * pqble_link.h - one-message mailbox on top of pqble_rx reassembly (both roles).
 *
 * The Bluetooth RX callback feeds fragments with pqble_link_feed(). A complete
 * message (or a reassembly error) wakes the handshake thread, which reads it from
 * link_rx.buf and then calls pqble_link_release(). The protocol is lock-step, so a
 * fragment that arrives while a complete message is still unread is an overrun
 * error. One static reassembly buffer per board; no heap.
 */
#ifndef PQBLE_LINK_H_
#define PQBLE_LINK_H_

#include <zephyr/kernel.h>
#include "pqble_proto.h"

#define PQBLE_RX_ERR_OVERRUN (-6)

static struct pqble_rx link_rx;
static K_SEM_DEFINE(link_sem, 0, 1);
static volatile int link_status; /* PQBLE_RX_DONE or a negative error */
static volatile uint8_t link_ready;
static volatile uint32_t link_frags;   /* fragments of the current message */
static volatile uint32_t link_t_first; /* k_cycle_get_32() at first fragment */
static volatile uint32_t link_t_last;  /* ... at last fragment */

static inline void pqble_link_reset(void)
{
	pqble_rx_reset(&link_rx);
	link_ready = 0;
	link_status = 0;
	link_frags = 0;
	k_sem_reset(&link_sem);
}

static inline void pqble_link_feed(const uint8_t *pdu, uint16_t len)
{
	if (link_ready) {
		link_status = PQBLE_RX_ERR_OVERRUN;
		k_sem_give(&link_sem);
		return;
	}
	if (link_frags == 0) {
		link_t_first = k_cycle_get_32();
	}
	link_frags++;
	int r = pqble_rx_feed(&link_rx, pdu, len);

	if (r == PQBLE_RX_DONE || r < 0) {
		link_t_last = k_cycle_get_32();
		link_status = r;
		link_ready = 1;
		k_sem_give(&link_sem);
	}
}

/* Waits for the next complete message. Returns PQBLE_RX_DONE, a negative
 * reassembly error, or -EAGAIN on timeout.
 */
static inline int pqble_link_wait(k_timeout_t timeout)
{
	if (k_sem_take(&link_sem, timeout) != 0) {
		return -EAGAIN;
	}
	return link_status;
}

static inline void pqble_link_release(void)
{
	link_frags = 0;
	link_ready = 0;
}

#endif
