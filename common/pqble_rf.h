/*
 * pqble_rf.h - link-layer radio statistics per handshake (CONFIG_PQBLE_RF_STATS).
 *
 * Source: the SoftDevice Controller's QoS connection event reports (one per connection event,
 * vendor-specific HCI event): packets received with good / bad CRC, NAKs from the peer and
 * events closed by a receive timeout, plus the data channel used. These are real link-layer
 * counts of this device's receptions; BLE retransmits every lost packet, so they explain extra
 * time and energy rather than lost application data.
 *
 * Output after each handshake (same run id as CSV_C / CSV_P):
 *   CSV_R,<role>,<run>,<events>,<crc_ok>,<crc_err>,<nak>,<rx_timeouts>,<per_ppm>,<rssi_dbm>,<tx_dbm>
 *   CSV_RCH,<role>,<run>,<crc errors on channel 0>,...,<channel 36>
 * per_ppm = crc_err / (crc_ok + crc_err) in parts per million.
 */
#ifndef PQBLE_RF_H_
#define PQBLE_RF_H_

#include <zephyr/bluetooth/conn.h>

#if defined(CONFIG_PQBLE_RF_STATS)
/* after bt_enable(): registers the event callback and enables the reports. 0 on success. */
int pqble_rf_init(void);
/* zero the counters at the start of a handshake */
void pqble_rf_begin(void);
/* print CSV_R / CSV_RCH for this handshake; reads the RSSI of conn if it is still connected */
void pqble_rf_report(const char *role, uint32_t run, struct bt_conn *conn);
#else
static inline int pqble_rf_init(void) { return 0; }
static inline void pqble_rf_begin(void) {}
static inline void pqble_rf_report(const char *role, uint32_t run, struct bt_conn *conn)
{
	(void)role; (void)run; (void)conn;
}
#endif

#endif
