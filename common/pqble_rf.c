/* pqble_rf.c - see pqble_rf.h */
#include "pqble_rf.h"

#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/hci_vs.h>
#include <zephyr/net_buf.h>
#include <bluetooth/hci_vs_sdc.h>

#define NCH 37

struct rf_acc {
	uint32_t events, crc_ok, crc_err, nak, rx_timeouts;
	uint16_t ch_err[NCH];
};

static struct rf_acc acc;
static struct k_spinlock lock;

static bool on_vs_evt(struct net_buf_simple *buf)
{
	uint8_t code = net_buf_simple_pull_u8(buf);
	const sdc_hci_subevent_vs_qos_conn_event_report_t *e;

	if (code != SDC_HCI_SUBEVENT_VS_QOS_CONN_EVENT_REPORT) {
		return false;
	}
	e = (const void *)buf->data;

	k_spinlock_key_t key = k_spin_lock(&lock);

	acc.events++;
	acc.crc_ok += e->crc_ok_count;
	acc.crc_err += e->crc_error_count;
	acc.nak += e->nak_count;
	acc.rx_timeouts += e->rx_timeout;
	if (e->channel_index < NCH) {
		acc.ch_err[e->channel_index] += e->crc_error_count;
	}
	k_spin_unlock(&lock, key);
	return true;
}

int pqble_rf_init(void)
{
	sdc_hci_cmd_vs_qos_conn_event_report_enable_t en = {.enable = 1};
	int err = bt_hci_register_vnd_evt_cb(on_vs_evt);

	if (err) {
		printk("RF stats: vendor event callback failed %d\n", err);
		return err;
	}
	err = hci_vs_sdc_qos_conn_event_report_enable(&en);
	if (err) {
		printk("RF stats: QoS report enable failed %d\n", err);
		return err;
	}
	printk("RF stats: QoS connection event reports on, TX power %d dBm\n",
	       CONFIG_BT_CTLR_TX_PWR_DBM);
	return 0;
}

void pqble_rf_begin(void)
{
	k_spinlock_key_t key = k_spin_lock(&lock);

	memset(&acc, 0, sizeof(acc));
	k_spin_unlock(&lock, key);
}

static int read_rssi(struct bt_conn *conn, int8_t *rssi)
{
	struct bt_hci_cp_read_rssi *cp;
	struct bt_hci_rp_read_rssi *rp;
	struct net_buf *buf, *rsp = NULL;
	uint16_t handle;
	int err;

	if (!conn || bt_hci_get_conn_handle(conn, &handle)) {
		return -ENOTCONN;
	}
	buf = bt_hci_cmd_alloc(K_MSEC(100));
	if (!buf) {
		return -ENOBUFS;
	}
	cp = net_buf_add(buf, sizeof(*cp));
	cp->handle = sys_cpu_to_le16(handle);
	err = bt_hci_cmd_send_sync(BT_HCI_OP_READ_RSSI, buf, &rsp);
	if (err) {
		return err;
	}
	rp = (void *)rsp->data;
	*rssi = rp->status ? 127 : rp->rssi;
	net_buf_unref(rsp);
	return 0;
}

void pqble_rf_report(const char *role, uint32_t run, struct bt_conn *conn)
{
	struct rf_acc a;
	int8_t rssi = 127; /* 127 = not available (disconnected) */
	k_spinlock_key_t key = k_spin_lock(&lock);

	a = acc;
	k_spin_unlock(&lock, key);
	(void)read_rssi(conn, &rssi);

	uint32_t rx = a.crc_ok + a.crc_err;
	uint32_t per_ppm = rx ? (uint32_t)((uint64_t)a.crc_err * 1000000u / rx) : 0;

	printk("CSV_R,%s,%u,%u,%u,%u,%u,%u,%u,%d,%d\n", role, run, a.events, a.crc_ok, a.crc_err,
	       a.nak, a.rx_timeouts, per_ppm, rssi, CONFIG_BT_CTLR_TX_PWR_DBM);
	/* one printk per line: with deferred logging every printk call is one log message, and 38 small
	 * ones overflowed the log buffer and dropped the CSV_C / CSV_R lines (first base run, 2026-12-23) */
	char line[16 + NCH * 6];
	int n = snprintk(line, sizeof(line), "CSV_RCH,%s,%u", role, run);

	for (int i = 0; i < NCH && n < (int)sizeof(line) - 7; i++) {
		n += snprintk(&line[n], sizeof(line) - n, ",%u", a.ch_err[i]);
	}
	printk("%s\n", line);
}
