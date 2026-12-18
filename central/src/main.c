/*
 * pqble central - Step 6 transport test.
 * Scans for the pqble service, connects, applies the MTU/DLE configuration under
 * test, subscribes to TX, reassembles the 1216-byte P2C dummy, then sends the
 * 1120-byte C2P dummy by Write Without Response.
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
static const uint8_t svc_uuid_raw[16] = {PQBLE_UUID_SVC_VAL};

static struct bt_conn *cur_conn;
static K_SEM_DEFINE(sem_connected, 0, 1);
static K_SEM_DEFINE(sem_mtu, 0, 1);
static K_SEM_DEFINE(sem_dle, 0, 1);
static K_SEM_DEFINE(sem_disc, 0, 1);
static K_SEM_DEFINE(sem_rx_done, 0, 1);

static uint16_t svc_start, svc_end, tx_handle, rx_handle;

/* Static buffers only */
static uint8_t tx_msg[PQBLE_MAX_MSG_LEN];
static uint8_t frag[247];
static struct pqble_rx rx_state;
static volatile int rx_result;
static int64_t rx_t0, rx_t1;
static uint32_t rx_frags;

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
	/* The peripheral requests the PHY in its connected callback; the central
	 * requests it again from main() after setup, to avoid a simultaneous
	 * procedure collision (HCI status 0x3A).
	 */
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

static void log_link(struct bt_conn *conn)
{
	struct bt_conn_info info;

	if (bt_conn_get_info(conn, &info) == 0) {
		printk("[C] LINK frag=%u att_mtu=%u ll_tx=%u/%uus ll_rx=%u/%uus phy_tx=%u phy_rx=%u "
		       "interval_us=%u\n",
		       pqble_frag_size(bt_gatt_get_mtu(conn), CONFIG_PQBLE_FRAG_SIZE),
		       bt_gatt_get_mtu(conn), info.le.data_len->tx_max_len,
		       info.le.data_len->tx_max_time, info.le.data_len->rx_max_len,
		       info.le.data_len->rx_max_time, info.le.phy->tx_phy, info.le.phy->rx_phy,
		       info.le.interval_us);
	}
}

/* ---------- MTU ---------- */
static void mtu_cb(struct bt_conn *conn, uint8_t err, struct bt_gatt_exchange_params *params)
{
	printk("[C] MTU exchange %s, att_mtu=%u\n", err ? "failed" : "done", bt_gatt_get_mtu(conn));
	k_sem_give(&sem_mtu);
}

/* ---------- discovery ---------- */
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

/* ---------- notifications ---------- */
static uint8_t notify_cb(struct bt_conn *conn, struct bt_gatt_subscribe_params *params,
			 const void *data, uint16_t length)
{
	if (!data) {
		params->value_handle = 0;
		return BT_GATT_ITER_STOP;
	}
	if (rx_frags == 0) {
		rx_t0 = k_uptime_get();
	}
	rx_frags++;
	int r = pqble_rx_feed(&rx_state, data, length);

	if (r == PQBLE_RX_DONE) {
		rx_t1 = k_uptime_get();
		rx_result = r;
		k_sem_give(&sem_rx_done);
	} else if (r < 0) {
		rx_result = r;
		k_sem_give(&sem_rx_done);
	}
	return BT_GATT_ITER_CONTINUE;
}

static int send_message(struct bt_conn *conn, uint8_t type, const uint8_t *msg, uint16_t total,
			uint32_t *nfrags)
{
	uint16_t mtu = bt_gatt_get_mtu(conn);
	uint16_t chunk = pqble_frag_size(mtu, CONFIG_PQBLE_FRAG_SIZE) - PQBLE_FRAG_HDR_LEN;
	uint16_t off = 0;
	uint8_t seq = 0;

	while (off < total) {
		uint16_t n = MIN(chunk, total - off);
		int err;

		pqble_put_hdr(frag, type, seq, total);
		memcpy(&frag[PQBLE_FRAG_HDR_LEN], &msg[off], n);
		do {
			err = bt_gatt_write_without_response(conn, rx_handle, frag,
							     n + PQBLE_FRAG_HDR_LEN, false);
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

	printk("[C] pqble central, Step 6 transport test: mtu_exchange=%d dle=%d frag_cfg=%d "
	       "interval=%d\n",
	       IS_ENABLED(CONFIG_PQBLE_MTU_EXCHANGE), IS_ENABLED(CONFIG_PQBLE_DLE),
	       CONFIG_PQBLE_FRAG_SIZE, CONFIG_PQBLE_CONN_INTERVAL);
	for (size_t i = 0; i < PQBLE_XWING_CT_LEN; i++) {
		tx_msg[i] = pqble_dummy_byte(PQBLE_MSG_DUMMY_C2P, i);
	}

	err = bt_enable(NULL);
	if (err) {
		printk("[C] bt_enable failed %d\n", err);
		return 0;
	}

	for (;;) {
		k_sem_reset(&sem_connected);
		err = bt_le_scan_start(BT_LE_SCAN_ACTIVE, scan_cb);
		printk("[C] scanning (err %d)\n", err);
		k_sem_take(&sem_connected, K_FOREVER);
		struct bt_conn *conn = cur_conn;

		log_link(conn);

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

		/* discover service and characteristics */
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
		log_link(conn);

		for (int run = 0; run < CONFIG_PQBLE_RUNS; run++) {
			pqble_rx_reset(&rx_state);
			rx_frags = 0;
			k_sem_reset(&sem_rx_done);

			/* subscribing triggers the peripheral to send the P2C message */
			if (run == 0) {
				static struct bt_gatt_discover_params ccc_disc;

				sub_params.notify = notify_cb;
				sub_params.value = BT_GATT_CCC_NOTIFY;
				sub_params.value_handle = tx_handle;
				sub_params.ccc_handle = BT_GATT_AUTO_DISCOVER_CCC_HANDLE;
				sub_params.end_handle = svc_end;
				sub_params.disc_params = &ccc_disc;
				err = bt_gatt_subscribe(conn, &sub_params);
				printk("[C] subscribe err %d\n", err);
			}

			if (k_sem_take(&sem_rx_done, K_SECONDS(30)) != 0) {
				printk("[C] RESULT FAIL: no P2C message within 30 s\n");
				break;
			}
			if (rx_result != PQBLE_RX_DONE) {
				printk("[C] RESULT FAIL: reassembly error %d after %u frags\n",
				       rx_result, rx_frags);
				break;
			}
			int v = verify_dummy(rx_state.type, rx_state.buf, rx_state.total);
			bool ok = rx_state.type == PQBLE_MSG_DUMMY_P2C &&
				  rx_state.total == PQBLE_XWING_PK_LEN && v == 0;

			printk("[C] RX P2C type=0x%02x len=%u frags=%u fnv=0x%08x rx_ms=%lld %s\n",
			       rx_state.type, rx_state.total, rx_frags,
			       pqble_fnv1a(rx_state.buf, rx_state.total), rx_t1 - rx_t0,
			       ok ? "OK" : "MISMATCH");

			uint32_t nfr = 0;
			int64_t t0 = k_uptime_get();

			err = send_message(conn, PQBLE_MSG_DUMMY_C2P, tx_msg, PQBLE_XWING_CT_LEN,
					   &nfr);
			int64_t t1 = k_uptime_get();

			printk("[C] TX C2P len=%u frags=%u fnv=0x%08x queue_ms=%lld err=%d\n",
			       PQBLE_XWING_CT_LEN, nfr, pqble_fnv1a(tx_msg, PQBLE_XWING_CT_LEN),
			       t1 - t0, err);
			printk("[C] RESULT %s\n", ok && !err ? "OK" : "FAIL");
		}
		log_link(conn);

		/* stay connected; wait for disconnect before scanning again */
		while (cur_conn) {
			k_sleep(K_MSEC(500));
		}
	}
	return 0;
}
