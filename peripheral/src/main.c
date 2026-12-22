/*
 * pqble peripheral (responder) - Step 8/9: X-Wing handshake over GATT.
 *
 * Per handshake (see common/pqble_hs.h for the message flow and key schedule):
 *   START -> fresh X-Wing key pair -> PK (Notify) -> CT -> decapsulate ->
 *   CONFIRM_P (Notify) -> CONFIRM_C -> verify -> OK.
 * Every wait has a timeout; any error sends ABORT, wipes all key material and
 * returns to waiting for START. Static buffers only.
 *
 * Output (after each handshake, never during it):
 *   [P] HS run=<n> OK fp=<16 hex>   or   [P] HS run=<n> FAIL <reason>
 *   CSV_P,<run>,<ok>,<abort>,<mtu>,<frag>,<keygen_cyc>,<decaps_cyc>,<kdf_cyc>,
 *         <verify_cyc>,<rng_cyc>,<ct_rx_us>,<ct_frags>,<e2e_us>,<pk_frags>
 */
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/bluetooth/crypto.h>
#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>

#include "pqble_proto.h"
#include "pqble_link.h"
#include "pqble_hs.h"
#include "pqble_instr.h"
#include "xwing.h"
#include "xwing_x25519.h"
#include "pqble_auth.h"
#include "pqble_rf.h"
#if defined(CONFIG_PQBLE_CTRL)
#include "pqble_ctrl.h"
#endif

static struct bt_uuid_128 svc_uuid = BT_UUID_INIT_128(PQBLE_UUID_SVC_VAL);
static struct bt_uuid_128 tx_uuid = BT_UUID_INIT_128(PQBLE_UUID_TX_VAL);
static struct bt_uuid_128 rx_uuid = BT_UUID_INIT_128(PQBLE_UUID_RX_VAL);

static struct bt_conn *cur_conn;
static volatile bool subscribed;

/* Static buffers only */
static uint8_t frag[247];
static uint8_t confirm_p[PQBLE_CONFIRM_P_LEN]; /* tag_P [|| sig_P] */
static uint8_t sig_rnd[32];
static struct xwing_dk dk;   /* expanded ephemeral decapsulation key + pk */
static uint8_t seed[XWING_SEED_LEN];
static struct pqble_hs hs;

static void ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	subscribed = (value & BT_GATT_CCC_NOTIFY) != 0;
	printk("[P] CCC 0x%04x\n", value);
}

static ssize_t rx_write(struct bt_conn *conn, const struct bt_gatt_attr *attr, const void *buf,
			uint16_t len, uint16_t offset, uint8_t flags)
{
	pqble_link_feed(buf, len);
	return len;
}

BT_GATT_SERVICE_DEFINE(pqble_svc, BT_GATT_PRIMARY_SERVICE(&svc_uuid),
	BT_GATT_CHARACTERISTIC(&tx_uuid.uuid, BT_GATT_CHRC_NOTIFY, BT_GATT_PERM_NONE, NULL, NULL,
			       NULL),
	BT_GATT_CCC(ccc_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),
	BT_GATT_CHARACTERISTIC(&rx_uuid.uuid, BT_GATT_CHRC_WRITE_WITHOUT_RESP, BT_GATT_PERM_WRITE,
			       NULL, rx_write, NULL), );

static const struct bt_data ad[] = {
	BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
	BT_DATA_BYTES(BT_DATA_UUID128_ALL, PQBLE_UUID_SVC_VAL),
};
static const struct bt_data sd[] = {
	BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME, sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static void log_link(struct bt_conn *conn)
{
	struct bt_conn_info info;

	if (bt_conn_get_info(conn, &info) == 0) {
		printk("[P] LINK frag=%u att_mtu=%u ll_tx=%u/%uus ll_rx=%u/%uus phy_tx=%u phy_rx=%u "
		       "interval_us=%u\n",
		       pqble_frag_size(bt_gatt_get_mtu(conn), CONFIG_PQBLE_FRAG_SIZE),
		       bt_gatt_get_mtu(conn), info.le.data_len->tx_max_len,
		       info.le.data_len->tx_max_time, info.le.data_len->rx_max_len,
		       info.le.data_len->rx_max_time, info.le.phy->tx_phy, info.le.phy->rx_phy,
		       info.le.interval_us);
	}
}

static void connected(struct bt_conn *conn, uint8_t err)
{
	if (err) {
		printk("[P] connect failed 0x%02x\n", err);
		return;
	}
	cur_conn = bt_conn_ref(conn);
	pqble_link_reset();
	printk("[P] connected, pin PHY %s err %d\n", IS_ENABLED(CONFIG_PQBLE_PHY_2M) ? "2M" : "1M",
	       pqble_pin_phy(conn));
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
	printk("[P] disconnected reason 0x%02x\n", reason);
	subscribed = false;
	if (cur_conn) {
		bt_conn_unref(cur_conn);
		cur_conn = NULL;
	}
	k_sem_give(&link_sem); /* wake the handshake thread */
}

static void le_data_len_updated(struct bt_conn *conn, struct bt_conn_le_data_len_info *info)
{
	printk("[P] DLE updated tx=%u rx=%u\n", info->tx_max_len, info->rx_max_len);
}

static void le_phy_updated(struct bt_conn *conn, struct bt_conn_le_phy_info *param)
{
	printk("[P] PHY updated tx=%u rx=%u\n", param->tx_phy, param->rx_phy);
}

static void adv_restart(struct k_work *w)
{
	int err = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));

	printk("[P] advertising (err %d)\n", err);
}
static K_WORK_DEFINE(adv_work, adv_restart);

static void recycled(void)
{
	k_work_submit(&adv_work);
}

BT_CONN_CB_DEFINE(conn_cb) = {
	.connected = connected,
	.disconnected = disconnected,
	.recycled = recycled,
	.le_data_len_updated = le_data_len_updated,
	.le_phy_updated = le_phy_updated,
};

static int send_message(struct bt_conn *conn, uint8_t type, const uint8_t *msg, uint16_t total,
			uint32_t *nfrags)
{
	uint16_t mtu = bt_gatt_get_mtu(conn);
	uint16_t chunk = pqble_frag_size(mtu, CONFIG_PQBLE_FRAG_SIZE) - PQBLE_FRAG_HDR_LEN;
	uint16_t off = 0;
	uint8_t seq = 0;
	const struct bt_gatt_attr *attr = &pqble_svc.attrs[1];

	while (off < total) {
		uint16_t n = MIN(chunk, total - off);
		int err;

		pqble_put_hdr(frag, type, seq, total);
		memcpy(&frag[PQBLE_FRAG_HDR_LEN], &msg[off], n);
		do {
			err = bt_gatt_notify(conn, attr, frag, n + PQBLE_FRAG_HDR_LEN);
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
	if (cur_conn && subscribed) {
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

/* Waits for a message of the given type and exact length. 0 or an abort code
 * (0x80 + reason if the peer aborted).
 */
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

struct p_stats {
	uint32_t run;
	uint32_t keygen, decaps, kdf, verify, rng, sign, sigver;
	uint32_t ct_rx_us, ct_frags, pk_frags, e2e_us;
};

static void handshake(void)
{
	struct p_stats s = {0};
	uint32_t w0, c0;
	int abort = 0;

	/* START is already in link_rx */
	w0 = pqble_wall();
	pqble_rf_begin();
	pqble_mark(PQBLE_PIN_HS, 1);
#if defined(CONFIG_PQBLE_CTRL)
	pqble_ctrl_hs_active = 1;
#endif
	if (link_rx.type != PQBLE_MSG_START || link_rx.total != PQBLE_START_LEN) {
		abort = PQBLE_ABORT_UNEXPECTED;
		pqble_link_release();
		goto out;
	}
	s.run = sys_get_le32(link_rx.buf);
	pqble_hs_start(&hs);
	pqble_hs_absorb(&hs, PQBLE_MSG_START, link_rx.buf, PQBLE_START_LEN);
	pqble_link_release();

	c0 = pqble_cyc();
	bt_rand(seed, sizeof(seed));
	s.rng = pqble_cyc() - c0;

	pqble_mark(PQBLE_PIN_CRYPTO, 1);
	c0 = pqble_cyc();
	xwing_expand(&dk, seed); /* KeyGen: sk_M, sk_X, pk = pk_M || pk_X */
	s.keygen = pqble_cyc() - c0;
	pqble_mark(PQBLE_PIN_CRYPTO, 0);
	xwing_wipe(seed, sizeof(seed));
	if (CONFIG_PQBLE_FAULT == 2) {
		dk.pk[0] = 0xff; /* first ML-KEM coefficient becomes 0xfff >= q */
		dk.pk[1] |= 0x0f;
	}
	pqble_hs_absorb(&hs, PQBLE_MSG_PK, dk.pk, XWING_PK_LEN);

	if (send_message(cur_conn, PQBLE_MSG_PK, dk.pk, XWING_PK_LEN, &s.pk_frags)) {
		abort = PQBLE_ABORT_INTERNAL;
		goto out;
	}

	abort = expect(PQBLE_MSG_CT, XWING_CT_LEN);
	if (abort) {
		pqble_link_release();
		goto out;
	}
	s.ct_rx_us = pqble_wall_us(link_t_first, link_t_last);
	s.ct_frags = link_frags;
	pqble_hs_absorb(&hs, PQBLE_MSG_CT, link_rx.buf, XWING_CT_LEN);

	pqble_mark(PQBLE_PIN_CRYPTO, 1);
	c0 = pqble_cyc();
	xwing_decaps_dk(hs.ss, link_rx.buf, &dk);
	s.decaps = pqble_cyc() - c0;
	pqble_link_release();
	c0 = pqble_cyc();
	if (IS_ENABLED(CONFIG_PQBLE_AUTH_PSK)) {
		pqble_auth_psk_mix(hs.ss);
	}
	pqble_hs_derive(&hs);
	s.kdf = pqble_cyc() - c0;
	xw_x25519_flush();
	pqble_mark(PQBLE_PIN_CRYPTO, 0);
	xwing_wipe(&dk, sizeof(dk));

	memcpy(confirm_p, hs.tag_p, PQBLE_CONFIRM_LEN);
#if PQBLE_CONFIRM_P_LEN > PQBLE_CONFIRM_LEN
	bt_rand(sig_rnd, sizeof(sig_rnd));
	pqble_mark(PQBLE_PIN_CRYPTO, 1);
	c0 = pqble_cyc();
	int sr = pqble_auth_sign(&confirm_p[PQBLE_CONFIRM_LEN], hs.th, sig_rnd);

	s.sign = pqble_cyc() - c0;
	pqble_mark(PQBLE_PIN_CRYPTO, 0);
	xwing_wipe(sig_rnd, sizeof(sig_rnd));
	if (sr) {
		abort = PQBLE_ABORT_INTERNAL;
		goto out;
	}
#endif
	if (send_message(cur_conn, PQBLE_MSG_CONFIRM_P, confirm_p, PQBLE_CONFIRM_P_LEN, NULL)) {
		abort = PQBLE_ABORT_INTERNAL;
		goto out;
	}

	abort = expect(PQBLE_MSG_CONFIRM_C, PQBLE_CONFIRM_C_LEN);
#if PQBLE_CONFIRM_C_LEN > PQBLE_CONFIRM_LEN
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
		if (pqble_hs_tag_eq(link_rx.buf, hs.tag_c) != 0) {
			abort = PQBLE_ABORT_CONFIRM;
		}
		s.verify = pqble_cyc() - c0;
	}
	pqble_link_release();

out:
	s.e2e_us = pqble_wall_us(w0, pqble_wall());
	pqble_mark(PQBLE_PIN_HS, 0);
#if defined(CONFIG_PQBLE_CTRL)
	pqble_ctrl_hs_active = 0;
#endif
	pqble_mark(PQBLE_PIN_CRYPTO, 0);
	if (abort && abort < 0x80) {
		send_abort((uint8_t)abort);
	}
	uint16_t mtu = cur_conn ? bt_gatt_get_mtu(cur_conn) : 0;

	if (!abort) {
		printk("[P] HS run=%u OK fp=", s.run);
		for (int i = 0; i < PQBLE_HS_FP_LEN; i++) {
			printk("%02x", hs.fp[i]);
		}
		printk("\n");
	} else {
		printk("[P] HS run=%u FAIL %s\n", s.run, abort_str(abort));
	}
	printk("CSV_P,%u,%d,%d,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n", s.run, abort == 0, abort, mtu,
	       pqble_frag_size(mtu ? mtu : 23, CONFIG_PQBLE_FRAG_SIZE), s.keygen, s.decaps, s.kdf,
	       s.verify, s.rng, s.ct_rx_us, s.ct_frags, s.e2e_us, s.pk_frags, s.sign, s.sigver);
	pqble_rf_report("P", s.run, cur_conn);
	pqble_hs_wipe(&hs);
	xwing_wipe(&dk, sizeof(dk));
	xw_x25519_flush();
#if defined(CONFIG_PQBLE_CTRL)
	pqble_ctrl_report(s.run);
#endif
	if (s.run == 0 && cur_conn) {
		log_link(cur_conn);
	}
	if (s.run == 0 || (s.run + 1) % 10 == 0) {
		pqble_stack_report("[P]");
	}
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
	if (pqble_auth_init(PQBLE_ROLE_P) != 0) {
		printk("auth init failed\n");
		return 0;
	}
	printk("auth: %s\n", pqble_auth_mode());
#if defined(CONFIG_PQBLE_CTRL)
	if (pqble_ctrl_start() != 0) {
		printk("ctrl start failed\n");
	}
#endif
	printk("[P] pqble peripheral, X-Wing handshake (draft-11): frag_cfg=%d fault=%d phy=%s\n",
	       CONFIG_PQBLE_FRAG_SIZE, CONFIG_PQBLE_FAULT,
	       IS_ENABLED(CONFIG_PQBLE_PHY_2M) ? "2M" : "1M");
	printk("CSV_P,run,ok,abort,att_mtu,frag,keygen_cyc,decaps_cyc,kdf_cyc,verify_cyc,rng_cyc,"
	       "ct_rx_us,ct_frags,e2e_us,pk_frags\n");

	err = bt_enable(NULL);
	if (err) {
		printk("[P] bt_enable failed %d\n", err);
		return 0;
	}
	if (pqble_rf_init() != 0) {
		printk("[P] RF stats init failed\n");
	}
	k_work_submit(&adv_work);

	for (;;) {
		int r = pqble_link_wait(K_FOREVER);

		if (!cur_conn || r == -EAGAIN) {
			/* disconnect, or semaphore reset on a new connection */
			pqble_link_release();
			continue;
		}
		if (r != PQBLE_RX_DONE) {
			printk("[P] framing error %d while idle\n", r);
			pqble_link_reset();
			send_abort(PQBLE_ABORT_FRAMING);
			continue;
		}
		if (link_rx.type != PQBLE_MSG_START) {
			/* stray message after an abort, or a peer ABORT: ignore */
			pqble_link_release();
			continue;
		}
		handshake();
	}
	return 0;
}
