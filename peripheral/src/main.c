/*
 * pqble peripheral - Step 6 transport test.
 * Sends a 1216-byte dummy message by Notify once the central subscribes,
 * receives a 1120-byte dummy message by Write Without Response, and checks both
 * against the deterministic pattern in pqble_proto.h.
 */
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <errno.h>

#include "pqble_proto.h"

static struct bt_uuid_128 svc_uuid = BT_UUID_INIT_128(PQBLE_UUID_SVC_VAL);
static struct bt_uuid_128 tx_uuid = BT_UUID_INIT_128(PQBLE_UUID_TX_VAL);
static struct bt_uuid_128 rx_uuid = BT_UUID_INIT_128(PQBLE_UUID_RX_VAL);

static struct bt_conn *cur_conn;
static K_SEM_DEFINE(sem_subscribed, 0, 1);
static K_SEM_DEFINE(sem_rx_done, 0, 1);

/* Static buffers only */
static uint8_t tx_msg[PQBLE_MAX_MSG_LEN];
static uint8_t frag[247];
static struct pqble_rx rx_state;
static volatile int rx_result;
static int64_t rx_t0, rx_t1;
static uint32_t rx_frags;

static void ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	printk("[P] CCC 0x%04x\n", value);
	if (value & BT_GATT_CCC_NOTIFY) {
		k_sem_give(&sem_subscribed);
	}
}

static ssize_t rx_write(struct bt_conn *conn, const struct bt_gatt_attr *attr, const void *buf,
			uint16_t len, uint16_t offset, uint8_t flags)
{
	if (rx_frags == 0) {
		rx_t0 = k_uptime_get();
	}
	rx_frags++;
	int r = pqble_rx_feed(&rx_state, buf, len);

	if (r == PQBLE_RX_DONE) {
		rx_t1 = k_uptime_get();
		rx_result = r;
		k_sem_give(&sem_rx_done);
	} else if (r < 0) {
		rx_result = r;
		k_sem_give(&sem_rx_done);
	}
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

static void log_link(const char *who, struct bt_conn *conn)
{
	struct bt_conn_info info;

	if (bt_conn_get_info(conn, &info) == 0) {
		printk("[%s] LINK frag=%u att_mtu=%u ll_tx=%u/%uus ll_rx=%u/%uus phy_tx=%u phy_rx=%u "
		       "interval_us=%u\n",
		       who, pqble_frag_size(bt_gatt_get_mtu(conn), CONFIG_PQBLE_FRAG_SIZE),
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
	printk("[P] connected, pin PHY %s err %d\n", IS_ENABLED(CONFIG_PQBLE_PHY_2M) ? "2M" : "1M",
	       pqble_pin_phy(conn));
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
	printk("[P] disconnected reason 0x%02x\n", reason);
	if (cur_conn) {
		bt_conn_unref(cur_conn);
		cur_conn = NULL;
	}
}

static void le_data_len_updated(struct bt_conn *conn, struct bt_conn_le_data_len_info *info)
{
	printk("[P] DLE updated tx=%u rx=%u\n", info->tx_max_len, info->rx_max_len);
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

static void le_phy_updated(struct bt_conn *conn, struct bt_conn_le_phy_info *param)
{
	printk("[P] PHY updated tx=%u rx=%u\n", param->tx_phy, param->rx_phy);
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

		pqble_put_hdr(frag, type, seq, total);
		memcpy(&frag[PQBLE_FRAG_HDR_LEN], &msg[off], n);
		int err;

		do {
			err = bt_gatt_notify(conn, attr, frag, n + PQBLE_FRAG_HDR_LEN);
			if (err == -ENOMEM || err == -EAGAIN || err == -ENOBUFS) {
				k_sleep(K_MSEC(1));
			}
		} while (err == -ENOMEM || err == -EAGAIN || err == -ENOBUFS);
		if (err) {
			return err;
		}
		off += n;
		seq++;
	}
	*nfrags = seq;
	return 0;
}

static int verify_dummy(uint8_t type, const uint8_t *m, uint16_t n)
{
	for (uint16_t i = 0; i < n; i++) {
		if (m[i] != pqble_dummy_byte(type, i)) {
			return -(int)i - 1;
		}
	}
	return 0;
}

int main(void)
{
	int err;

	printk("[P] pqble peripheral, Step 6 transport test: frag_cfg=%d\n", CONFIG_PQBLE_FRAG_SIZE);
	for (size_t i = 0; i < PQBLE_XWING_PK_LEN; i++) {
		tx_msg[i] = pqble_dummy_byte(PQBLE_MSG_DUMMY_P2C, i);
	}

	err = bt_enable(NULL);
	if (err) {
		printk("[P] bt_enable failed %d\n", err);
		return 0;
	}
	k_work_submit(&adv_work);

	for (;;) {
		k_sem_take(&sem_subscribed, K_FOREVER);
		if (!cur_conn) {
			continue;
		}
		pqble_rx_reset(&rx_state);
		rx_frags = 0;
		log_link("P", cur_conn);

		uint32_t nfr = 0;
		int64_t t0 = k_uptime_get();

		err = send_message(cur_conn, PQBLE_MSG_DUMMY_P2C, tx_msg, PQBLE_XWING_PK_LEN, &nfr);
		int64_t t1 = k_uptime_get();

		printk("[P] TX P2C len=%u frags=%u fnv=0x%08x queue_ms=%lld err=%d\n",
		       PQBLE_XWING_PK_LEN, nfr, pqble_fnv1a(tx_msg, PQBLE_XWING_PK_LEN), t1 - t0,
		       err);

		if (k_sem_take(&sem_rx_done, K_SECONDS(30)) != 0) {
			printk("[P] RESULT FAIL: no C2P message within 30 s\n");
			continue;
		}
		if (rx_result != PQBLE_RX_DONE) {
			printk("[P] RESULT FAIL: reassembly error %d after %u frags\n", rx_result,
			       rx_frags);
			continue;
		}
		int v = verify_dummy(rx_state.type, rx_state.buf, rx_state.total);
		bool ok = rx_state.type == PQBLE_MSG_DUMMY_C2P &&
			  rx_state.total == PQBLE_XWING_CT_LEN && v == 0;

		printk("[P] RX C2P type=0x%02x len=%u frags=%u fnv=0x%08x rx_ms=%lld\n",
		       rx_state.type, rx_state.total, rx_frags,
		       pqble_fnv1a(rx_state.buf, rx_state.total), rx_t1 - rx_t0);
		printk("[P] RESULT %s\n", ok ? "OK" : "FAIL: content mismatch");
		log_link("P", cur_conn);
	}
	return 0;
}
