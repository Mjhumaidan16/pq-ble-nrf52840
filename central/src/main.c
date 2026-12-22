/*
 * pqble central (initiator) - Step 8/9: X-Wing handshake over GATT.
 *
 * Connects, applies the configuration under test (MTU exchange, DLE, PHY),
 * subscribes, then runs CONFIG_PQBLE_RUNS handshakes on the same connection:
 *   START -> PK -> check + encapsulate -> CT -> derive -> CONFIRM_P (verify)
 *   -> CONFIRM_C -> OK.
 * See common/pqble_hs.h for the message flow and key schedule.
 *
 * Output (after each handshake, never during it):
 *   [C] HS run=<n> OK fp=<16 hex>   or   [C] HS run=<n> FAIL <reason>
 *   CSV_C,<cfg>,<run>,<ok>,<abort>,<mtu>,<frag>,<ll_tx>,<ll_rx>,<phy>,<interval_us>,
 *         <encaps_cyc>,<kdf_cyc>,<verify_cyc>,<rng_cyc>,<pk_wait_us>,<pk_rx_us>,
 *         <pk_frags>,<ct_frags>,<ct_queue_us>,<confirm_wait_us>,<e2e_us>
 */
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/bluetooth/crypto.h>
#include <errno.h>
#include <string.h>

#include "pqble_proto.h"
#include "pqble_link.h"
#include "pqble_hs.h"
#include "pqble_instr.h"
#include "pqble_rf.h"
#include "xwing.h"
#include "xwing_x25519.h"
#include "pqble_auth.h"

static struct bt_uuid_128 svc_uuid = BT_UUID_INIT_128(PQBLE_UUID_SVC_VAL);
static struct bt_uuid_128 tx_uuid = BT_UUID_INIT_128(PQBLE_UUID_TX_VAL);
static struct bt_uuid_128 rx_uuid = BT_UUID_INIT_128(PQBLE_UUID_RX_VAL);
static const uint8_t svc_uuid_raw[16] = {PQBLE_UUID_SVC_VAL};

static struct bt_conn *cur_conn;
static K_SEM_DEFINE(sem_connected, 0, 1);
static K_SEM_DEFINE(sem_mtu, 0, 1);
static K_SEM_DEFINE(sem_dle, 0, 1);
static K_SEM_DEFINE(sem_disc, 0, 1);
static K_SEM_DEFINE(sem_sub, 0, 1);

static uint16_t svc_start, svc_end, tx_handle, rx_handle;

/* Static buffers only */
static uint8_t frag[247];
static uint8_t ct[XWING_CT_LEN];
static uint8_t eseed[XWING_ESEED_LEN];
static struct pqble_hs hs;

static struct bt_gatt_discover_params disc_params;
static struct bt_gatt_subscribe_params sub_params;
static struct bt_gatt_exchange_params mtu_params;

/* ---------- scanning ---------- */
static bool ad_has_svc(struct bt_data *data, void *user_data)
{
	bool *found = user_data;

	if (data->type == BT_DATA_UUID128_ALL || data->type == BT_DATA_UUID128_SOME) {
		for (int i = 0; i + 16 <= data->data_len; i += 16) {
			if (memcmp(&data->data[i], svc_uuid_raw, 16) == 0) {
				*found = true;
				return false;
			}
		}
	}
	return true;
}

static void scan_cb(const bt_addr_le_t *addr, int8_t rssi, uint8_t type, struct net_buf_simple *ad)
{
	bool found = false;
	char s[BT_ADDR_LE_STR_LEN];

	if (cur_conn) {
		return;
	}
	bt_data_parse(ad, ad_has_svc, &found);
	if (!found) {
		return;
	}
	bt_addr_le_to_str(addr, s, sizeof(s));
	printk("[C] found pqble peripheral %s rssi %d\n", s, rssi);
	bt_le_scan_stop();

	const struct bt_le_conn_param *cp =
		BT_LE_CONN_PARAM(CONFIG_PQBLE_CONN_INTERVAL, CONFIG_PQBLE_CONN_INTERVAL, 0, 400);
	int err = bt_conn_le_create(addr, BT_CONN_LE_CREATE_CONN, cp, &cur_conn);

	if (err) {
		printk("[C] create conn failed %d\n", err);
		cur_conn = NULL;
		bt_le_scan_start(BT_LE_SCAN_ACTIVE, scan_cb);
	}
}

/* ---------- connection callbacks ---------- */
static void connected(struct bt_conn *conn, uint8_t err)
{
	if (err) {
		printk("[C] connect failed 0x%02x\n", err);
		bt_conn_unref(cur_conn);
		cur_conn = NULL;
		bt_le_scan_start(BT_LE_SCAN_ACTIVE, scan_cb);
		return;
	}
	printk("[C] connected\n");
	k_sem_give(&sem_connected);
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
	printk("[C] disconnected reason 0x%02x\n", reason);
	if (cur_conn) {
		bt_conn_unref(cur_conn);
		cur_conn = NULL;
	}
	k_sem_give(&link_sem);
}

static void le_data_len_updated(struct bt_conn *conn, struct bt_conn_le_data_len_info *info)
{
	printk("[C] DLE updated tx=%u rx=%u\n", info->tx_max_len, info->rx_max_len);
	k_sem_give(&sem_dle);
}

static void le_phy_updated(struct bt_conn *conn, struct bt_conn_le_phy_info *param)
{
	printk("[C] PHY updated tx=%u rx=%u\n", param->tx_phy, param->rx_phy);
}

BT_CONN_CB_DEFINE(conn_cb) = {
	.connected = connected,
	.disconnected = disconnected,
	.le_data_len_updated = le_data_len_updated,
	.le_phy_updated = le_phy_updated,
};

struct link_info {
	uint16_t mtu, frag, ll_tx, ll_rx;
	uint8_t phy;
	uint32_t interval_us;
};

static void get_link(struct bt_conn *conn, struct link_info *li)
{
	struct bt_conn_info info;

	memset(li, 0, sizeof(*li));
	li->mtu = bt_gatt_get_mtu(conn);
	li->frag = pqble_frag_size(li->mtu, CONFIG_PQBLE_FRAG_SIZE);
	if (bt_conn_get_info(conn, &info) == 0) {
		li->ll_tx = info.le.data_len->tx_max_len;
		li->ll_rx = info.le.data_len->rx_max_len;
		li->phy = info.le.phy->tx_phy;
		li->interval_us = info.le.interval_us;
	}
}

static void log_link(struct bt_conn *conn)
{
	struct link_info li;

	get_link(conn, &li);
	printk("[C] LINK cfg=%s frag=%u att_mtu=%u ll_tx=%u ll_rx=%u phy=%u interval_us=%u\n",
	       CONFIG_PQBLE_CFG_NAME, li.frag, li.mtu, li.ll_tx, li.ll_rx, li.phy, li.interval_us);
}

static void mtu_cb(struct bt_conn *conn, uint8_t err, struct bt_gatt_exchange_params *params)
{
	printk("[C] MTU exchange %s, att_mtu=%u\n", err ? "failed" : "done", bt_gatt_get_mtu(conn));
	k_sem_give(&sem_mtu);
}

static uint8_t disc_cb(struct bt_conn *conn, const struct bt_gatt_attr *attr,
		       struct bt_gatt_discover_params *params)
{
	if (!attr) {
		k_sem_give(&sem_disc);
		return BT_GATT_ITER_STOP;
	}
	if (params->type == BT_GATT_DISCOVER_PRIMARY) {
		struct bt_gatt_service_val *sv = attr->user_data;

		svc_start = attr->handle;
		svc_end = sv->end_handle;
		k_sem_give(&sem_disc);
		return BT_GATT_ITER_STOP;
	}
	if (params->type == BT_GATT_DISCOVER_CHARACTERISTIC) {
		struct bt_gatt_chrc *ch = attr->user_data;

		if (!bt_uuid_cmp(ch->uuid, &tx_uuid.uuid)) {
			tx_handle = ch->value_handle;
		} else if (!bt_uuid_cmp(ch->uuid, &rx_uuid.uuid)) {
			rx_handle = ch->value_handle;
		}
	}
	return BT_GATT_ITER_CONTINUE;
}

static uint8_t notify_cb(struct bt_conn *conn, struct bt_gatt_subscribe_params *params,
			 const void *data, uint16_t length)
{
	if (!data) {
		params->value_handle = 0;
		return BT_GATT_ITER_STOP;
	}
	pqble_link_feed(data, length);
	return BT_GATT_ITER_CONTINUE;
}

static void subscribed_cb(struct bt_conn *conn, uint8_t err, struct bt_gatt_subscribe_params *p)
{
	printk("[C] subscribed err %u\n", err);
	k_sem_give(&sem_sub);
}

static int send_message(struct bt_conn *conn, uint8_t type, const uint8_t *msg, uint16_t total,
			uint32_t *nfrags)
{
	uint16_t mtu = bt_gatt_get_mtu(conn);
	uint16_t chunk = pqble_frag_size(mtu, CONFIG_PQBLE_FRAG_SIZE) - PQBLE_FRAG_HDR_LEN;
	uint16_t off = 0;
	uint8_t seq = 0;
	uint16_t hdr_total = total;

	if (CONFIG_PQBLE_FAULT == 3 && type == PQBLE_MSG_CT) {
		hdr_total = total - 1; /* lie about the length */
		total = total - 1;
	}
	while (off < total) {
		uint16_t n = MIN(chunk, total - off);
		int err;

		pqble_put_hdr(frag, type, seq, hdr_total);
		memcpy(&frag[PQBLE_FRAG_HDR_LEN], &msg[off], n);
		if (CONFIG_PQBLE_FAULT == 4 && type == PQBLE_MSG_CT && seq == 1) {
			off += n; /* drop fragment 1 */
			seq++;
			continue;
		}
		do {
			err = bt_gatt_write_without_response(conn, rx_handle, frag,
							     n + PQBLE_FRAG_HDR_LEN, false);
			if (err == -ENOMEM || err == -EAGAIN || err == -ENOBUFS) {
				k_sleep(K_MSEC(1));
			}
		} while ((err == -ENOMEM || err == -EAGAIN || err == -ENOBUFS) && cur_conn);
		if (err) {
			return err;
		}
		off += n;
		seq++;
	}
	if (nfrags) {
		*nfrags = seq;
	}
	return 0;
}

static void send_abort(uint8_t reason)
{
	if (cur_conn) {
		(void)send_message(cur_conn, PQBLE_MSG_ABORT, &reason, 1, NULL);
	}
}

static const char *abort_str(int a)
{
	switch (a) {
	case PQBLE_ABORT_TIMEOUT: return "timeout";
	case PQBLE_ABORT_FRAMING: return "framing";
	case PQBLE_ABORT_UNEXPECTED: return "unexpected message";
	case PQBLE_ABORT_PK_INVALID: return "pk invalid";
	case PQBLE_ABORT_CONFIRM: return "confirmation mismatch";
	case PQBLE_ABORT_AUTH: return "peer signature invalid";
	case 0x80 + PQBLE_ABORT_AUTH: return "peer abort: auth";
	case 0x80 + PQBLE_ABORT_TIMEOUT: return "peer abort: timeout";
	case 0x80 + PQBLE_ABORT_FRAMING: return "peer abort: framing";
	case 0x80 + PQBLE_ABORT_UNEXPECTED: return "peer abort: unexpected";
	case 0x80 + PQBLE_ABORT_PK_INVALID: return "peer abort: pk invalid";
	case 0x80 + PQBLE_ABORT_CONFIRM: return "peer abort: confirmation";
	default: return "internal";
	}
}

static int expect(uint8_t type, uint16_t len)
{
	int r = pqble_link_wait(K_MSEC(PQBLE_HS_TIMEOUT_MS));

	if (!cur_conn) {
		return PQBLE_ABORT_INTERNAL;
	}
	if (r == -EAGAIN) {
		return PQBLE_ABORT_TIMEOUT;
	}
	if (r != PQBLE_RX_DONE) {
		return PQBLE_ABORT_FRAMING;
	}
	if (link_rx.type == PQBLE_MSG_ABORT) {
		return 0x80 + (link_rx.total ? link_rx.buf[0] : 0);
	}
	if (link_rx.type != type || link_rx.total != len) {
		return PQBLE_ABORT_UNEXPECTED;
	}
	return 0;
}

struct c_stats {
	uint32_t encaps, kdf, verify, rng, sign, sigver;
	uint32_t pk_wait_us, pk_rx_us, pk_frags, ct_frags, ct_queue_us, confirm_wait_us, e2e_us;
};

static uint8_t confirm_c[PQBLE_CONFIRM_C_LEN]; /* tag_C [|| sig_C] */
static uint8_t sig_rnd[32];

static int handshake(struct bt_conn *conn, uint32_t run)
{
	struct c_stats s = {0};
	struct link_info li;
	uint8_t start[PQBLE_START_LEN];
	uint32_t w0, w1, c0;
	int abort = 0;

	get_link(conn, &li);
	pqble_link_reset();
	sys_put_le32(run, start);

	w0 = pqble_wall();
	pqble_rf_begin();
	pqble_mark(PQBLE_PIN_HS, 1);
	pqble_hs_start(&hs);
	pqble_hs_absorb(&hs, PQBLE_MSG_START, start, sizeof(start));
	if (send_message(conn, PQBLE_MSG_START, start, sizeof(start), NULL)) {
		abort = PQBLE_ABORT_INTERNAL;
		goto out;
	}

	abort = expect(PQBLE_MSG_PK, XWING_PK_LEN);
	if (abort) {
		pqble_link_release();
		goto out;
	}
	w1 = pqble_wall();
	s.pk_wait_us = pqble_wall_us(w0, w1);
	s.pk_rx_us = pqble_wall_us(link_t_first, link_t_last);
	s.pk_frags = link_frags;
	pqble_hs_absorb(&hs, PQBLE_MSG_PK, link_rx.buf, XWING_PK_LEN);

	c0 = pqble_cyc();
	bt_rand(eseed, sizeof(eseed));
	s.rng = pqble_cyc() - c0;

	pqble_mark(PQBLE_PIN_CRYPTO, 1);
	c0 = pqble_cyc();
	int er = xwing_encaps_derand(ct, hs.ss, link_rx.buf, eseed);

	s.encaps = pqble_cyc() - c0;
	pqble_mark(PQBLE_PIN_CRYPTO, 0);
	xwing_wipe(eseed, sizeof(eseed));
	xw_x25519_flush();
	pqble_link_release();
	if (er != XWING_OK) {
		abort = PQBLE_ABORT_PK_INVALID;
		goto out;
	}
	if (CONFIG_PQBLE_FAULT == 1) {
		ct[17] ^= 0x01; /* after encapsulation: P decapsulates a different ss */
	}
	pqble_hs_absorb(&hs, PQBLE_MSG_CT, ct, XWING_CT_LEN);

	w1 = pqble_wall();
	if (send_message(conn, PQBLE_MSG_CT, ct, XWING_CT_LEN, &s.ct_frags)) {
		abort = PQBLE_ABORT_INTERNAL;
		goto out;
	}
	s.ct_queue_us = pqble_wall_us(w1, pqble_wall());

	pqble_mark(PQBLE_PIN_CRYPTO, 1);
	c0 = pqble_cyc();
	if (IS_ENABLED(CONFIG_PQBLE_AUTH_PSK)) {
		pqble_auth_psk_mix(hs.ss);
	}
	pqble_hs_derive(&hs);
	s.kdf = pqble_cyc() - c0;
	pqble_mark(PQBLE_PIN_CRYPTO, 0);

	w1 = pqble_wall();
	abort = expect(PQBLE_MSG_CONFIRM_P, PQBLE_CONFIRM_P_LEN);
	s.confirm_wait_us = pqble_wall_us(w1, pqble_wall());
#if PQBLE_CONFIRM_P_LEN > PQBLE_CONFIRM_LEN
	if (!abort) {
		pqble_mark(PQBLE_PIN_CRYPTO, 1);
		c0 = pqble_cyc();
		if (pqble_auth_verify(&link_rx.buf[PQBLE_CONFIRM_LEN], hs.th) != 0) {
			abort = PQBLE_ABORT_AUTH;
		}
		s.sigver = pqble_cyc() - c0;
		pqble_mark(PQBLE_PIN_CRYPTO, 0);
	}
#endif
	if (!abort) {
		c0 = pqble_cyc();
		if (pqble_hs_tag_eq(link_rx.buf, hs.tag_p) != 0) {
			abort = PQBLE_ABORT_CONFIRM;
		}
		s.verify = pqble_cyc() - c0;
	}
	pqble_link_release();
	if (abort) {
		goto out;
	}
	memcpy(confirm_c, hs.tag_c, PQBLE_CONFIRM_LEN);
#if PQBLE_CONFIRM_C_LEN > PQBLE_CONFIRM_LEN
	bt_rand(sig_rnd, sizeof(sig_rnd));
	pqble_mark(PQBLE_PIN_CRYPTO, 1);
	c0 = pqble_cyc();
	if (pqble_auth_sign(&confirm_c[PQBLE_CONFIRM_LEN], hs.th, sig_rnd) != 0) {
		abort = PQBLE_ABORT_INTERNAL;
	}
	s.sign = pqble_cyc() - c0;
	pqble_mark(PQBLE_PIN_CRYPTO, 0);
	xwing_wipe(sig_rnd, sizeof(sig_rnd));
	if (abort) {
		goto out;
	}
#endif
	if (send_message(conn, PQBLE_MSG_CONFIRM_C, confirm_c, PQBLE_CONFIRM_C_LEN, NULL)) {
		abort = PQBLE_ABORT_INTERNAL;
	}

out:
	s.e2e_us = pqble_wall_us(w0, pqble_wall());
	pqble_mark(PQBLE_PIN_HS, 0);
	pqble_mark(PQBLE_PIN_CRYPTO, 0);
	if (abort && abort < 0x80) {
		send_abort((uint8_t)abort);
	}
	if (!abort) {
		printk("[C] HS run=%u OK fp=", run);
		for (int i = 0; i < PQBLE_HS_FP_LEN; i++) {
			printk("%02x", hs.fp[i]);
		}
		printk("\n");
	} else {
		printk("[C] HS run=%u FAIL %s\n", run, abort_str(abort));
	}
	printk("CSV_C,%s,%u,%d,%d,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
	       CONFIG_PQBLE_CFG_NAME, run, abort == 0, abort, li.mtu, li.frag, li.ll_tx, li.ll_rx, li.phy,
	       li.interval_us, s.encaps, s.kdf, s.verify, s.rng, s.pk_wait_us, s.pk_rx_us,
	       s.pk_frags, s.ct_frags, s.ct_queue_us, s.confirm_wait_us, s.e2e_us, s.sign, s.sigver);
	pqble_rf_report("C", run, cur_conn);
	pqble_hs_wipe(&hs);
	xwing_wipe(ct, sizeof(ct));
	return abort;
}

int main(void)
{
	int err;

	pqble_instr_init();
	if (xw_x25519_init() != 0) {
		printk("X25519 backend init failed\n");
		return 0;
	}
	printk("X25519 backend: %s\n", xw_x25519_backend());
	if (pqble_auth_init(PQBLE_ROLE_C) != 0) {
		printk("auth init failed\n");
		return 0;
	}
	printk("auth: %s\n", pqble_auth_mode());
	printk("[C] pqble central, X-Wing handshake (draft-11): cfg=%s mtu_exchange=%d dle=%d "
	       "frag_cfg=%d interval=%d phy=%s runs=%d fault=%d\n",
	       CONFIG_PQBLE_CFG_NAME, IS_ENABLED(CONFIG_PQBLE_MTU_EXCHANGE), IS_ENABLED(CONFIG_PQBLE_DLE),
	       CONFIG_PQBLE_FRAG_SIZE, CONFIG_PQBLE_CONN_INTERVAL,
	       IS_ENABLED(CONFIG_PQBLE_PHY_2M) ? "2M" : "1M", CONFIG_PQBLE_RUNS, CONFIG_PQBLE_FAULT);
	printk("CSV_C,cfg,run,ok,abort,att_mtu,frag,ll_tx,ll_rx,phy,interval_us,encaps_cyc,kdf_cyc,"
	       "verify_cyc,rng_cyc,pk_wait_us,pk_rx_us,pk_frags,ct_frags,ct_queue_us,"
	       "confirm_wait_us,e2e_us\n");

	err = bt_enable(NULL);
	if (err) {
		printk("[C] bt_enable failed %d\n", err);
		return 0;
	}
	if (pqble_rf_init() != 0) {
		printk("[C] RF stats init failed\n");
	}
	int ok = 0, run = 0, disconnects = 0;
	int64_t lost_at = 0;

	for (;;) {
		k_sem_reset(&sem_connected);
		err = bt_le_scan_start(BT_LE_SCAN_ACTIVE, scan_cb);
		printk("[C] scanning (err %d)\n", err);
		k_sem_take(&sem_connected, K_FOREVER);
		struct bt_conn *conn = cur_conn;

		if (IS_ENABLED(CONFIG_PQBLE_MTU_EXCHANGE)) {
			mtu_params.func = mtu_cb;
			k_sem_reset(&sem_mtu);
			err = bt_gatt_exchange_mtu(conn, &mtu_params);
			if (!err) {
				k_sem_take(&sem_mtu, K_SECONDS(5));
			}
		}
		if (IS_ENABLED(CONFIG_PQBLE_DLE)) {
			k_sem_reset(&sem_dle);
			err = bt_conn_le_data_len_update(conn, BT_LE_DATA_LEN_PARAM_MAX);
			printk("[C] DLE request err %d\n", err);
			if (!err) {
				k_sem_take(&sem_dle, K_SECONDS(5));
			}
		}
		for (int i = 0; i < 5; i++) {
			err = pqble_pin_phy(conn);
			if (!err) {
				break;
			}
			k_sleep(K_MSEC(200));
		}
		printk("[C] pin PHY %s err %d\n", IS_ENABLED(CONFIG_PQBLE_PHY_2M) ? "2M" : "1M",
		       err);

		svc_start = svc_end = tx_handle = rx_handle = 0;
		disc_params.uuid = &svc_uuid.uuid;
		disc_params.func = disc_cb;
		disc_params.start_handle = BT_ATT_FIRST_ATTRIBUTE_HANDLE;
		disc_params.end_handle = BT_ATT_LAST_ATTRIBUTE_HANDLE;
		disc_params.type = BT_GATT_DISCOVER_PRIMARY;
		k_sem_reset(&sem_disc);
		bt_gatt_discover(conn, &disc_params);
		k_sem_take(&sem_disc, K_SECONDS(10));

		disc_params.uuid = NULL;
		disc_params.start_handle = svc_start + 1;
		disc_params.end_handle = svc_end;
		disc_params.type = BT_GATT_DISCOVER_CHARACTERISTIC;
		k_sem_reset(&sem_disc);
		bt_gatt_discover(conn, &disc_params);
		k_sem_take(&sem_disc, K_SECONDS(10));
		printk("[C] discovered svc 0x%04x-0x%04x tx 0x%04x rx 0x%04x\n", svc_start, svc_end,
		       tx_handle, rx_handle);
		if (!tx_handle || !rx_handle) {
			printk("[C] RESULT FAIL: service not found\n");
			bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
			k_sleep(K_SECONDS(2));
			continue;
		}

		static struct bt_gatt_discover_params ccc_disc;

		sub_params.notify = notify_cb;
		sub_params.subscribe = subscribed_cb;
		sub_params.value = BT_GATT_CCC_NOTIFY;
		sub_params.value_handle = tx_handle;
		sub_params.ccc_handle = BT_GATT_AUTO_DISCOVER_CCC_HANDLE;
		sub_params.end_handle = svc_end;
		sub_params.disc_params = &ccc_disc;
		k_sem_reset(&sem_sub);
		err = bt_gatt_subscribe(conn, &sub_params);
		if (!err) {
			k_sem_take(&sem_sub, K_SECONDS(10));
		}
		k_sleep(K_MSEC(500)); /* let the PHY procedure settle before measuring */
		log_link(conn);
		if (lost_at) {
			printk("[C] RECONNECTED before run=%d after %lld ms\n", run,
			       k_uptime_get() - lost_at);
			lost_at = 0;
		}
		if (!IS_ENABLED(CONFIG_PQBLE_RECONNECT)) {
			ok = 0;
			run = 0;
		}

		for (; run < CONFIG_PQBLE_RUNS && cur_conn; run++) {
			if (handshake(conn, run) == 0) {
				ok++;
			}
			if (run == 0) {
				pqble_stack_report("[C]");
			}
			k_sleep(K_MSEC(CONFIG_PQBLE_RUN_GAP_MS));
		}
		if (IS_ENABLED(CONFIG_PQBLE_RECONNECT) && run < CONFIG_PQBLE_RUNS && !cur_conn) {
			disconnects++;
			lost_at = k_uptime_get();
			printk("[C] LINK LOST during/after run=%d (disconnect %d), reconnecting\n", run,
			       disconnects);
			/* the run in progress already printed its FAIL row and was counted */
			if (run < CONFIG_PQBLE_RUNS) {
				k_sleep(K_MSEC(500));
				continue;
			}
		}
		if (cur_conn) {
			log_link(conn);
		}
		pqble_stack_report("[C]");
		printk("[C] SUMMARY cfg=%s runs=%d ok=%d disconnects=%d\n", CONFIG_PQBLE_CFG_NAME,
		       CONFIG_PQBLE_RUNS, ok, disconnects);
		printk("[C] ALL DONE\n");
		run = 0;
		ok = 0;
		disconnects = 0;

		/* stay connected (demo); wait for a disconnect before scanning again */
		while (cur_conn) {
			k_sleep(K_MSEC(500));
		}
	}
	return 0;
}
