/*
 * pqble_proto.h - frozen wire protocol shared by the peripheral and central apps.
 *
 * Transport: one custom 128-bit GATT service with
 *   - TX characteristic  (Notify)                : peripheral -> central
 *   - RX characteristic  (Write Without Response): central    -> peripheral
 *
 * Every GATT PDU carries exactly one fragment:
 *   byte 0     type       (PQBLE_MSG_*)
 *   byte 1     seq        fragment index within the message, starts at 0
 *   byte 2..3  total_len  full message length, little endian (same in every fragment)
 *   byte 4..   payload    up to (ATT_MTU - 3 - PQBLE_FRAG_HDR_LEN) bytes
 *
 * Reassembly rules (receiver drops the message and reports an error otherwise):
 *   - seq must equal the expected next index (0, 1, 2, ...), no gaps or repeats
 *   - type and total_len must match fragment 0 of the message in progress
 *   - total_len must be <= PQBLE_MAX_MSG_LEN, and the received bytes must not exceed it
 *   - the message is complete when received bytes == total_len
 *
 * Static buffers only: no heap allocation anywhere in the data path.
 */
#ifndef PQBLE_PROTO_H_
#define PQBLE_PROTO_H_

#include <stdint.h>
#include <stddef.h>

/* 7a3f0001-5c2e-4b7a-9d4e-2b1f6c8a9e10 and siblings */
#define PQBLE_UUID_BASE(x) \
	BT_UUID_128_ENCODE(0x7a3f0000 | (x), 0x5c2e, 0x4b7a, 0x9d4e, 0x2b1f6c8a9e10)
#define PQBLE_UUID_SVC_VAL PQBLE_UUID_BASE(0x0001)
#define PQBLE_UUID_TX_VAL  PQBLE_UUID_BASE(0x0002) /* Notify, P -> C */
#define PQBLE_UUID_RX_VAL  PQBLE_UUID_BASE(0x0003) /* Write Without Response, C -> P */

#define PQBLE_FRAG_HDR_LEN 4

/* X-Wing (X25519 + ML-KEM-768), draft-connolly-cfrg-xwing-kem */
#define PQBLE_XWING_PK_LEN 1216
#define PQBLE_XWING_CT_LEN 1120
#define PQBLE_XWING_SS_LEN 32
#define PQBLE_CONFIRM_LEN  32

/* Peer authentication (CONFIG_PQBLE_AUTH_*): ML-DSA-44 signatures appended to the confirmations */
#define PQBLE_SIG_LEN 2420
#if defined(CONFIG_PQBLE_AUTH_SIG_P) || defined(CONFIG_PQBLE_AUTH_SIG_MUTUAL)
#define PQBLE_CONFIRM_P_LEN (PQBLE_CONFIRM_LEN + PQBLE_SIG_LEN)
#else
#define PQBLE_CONFIRM_P_LEN PQBLE_CONFIRM_LEN
#endif
#if defined(CONFIG_PQBLE_AUTH_SIG_MUTUAL)
#define PQBLE_CONFIRM_C_LEN (PQBLE_CONFIRM_LEN + PQBLE_SIG_LEN)
#else
#define PQBLE_CONFIRM_C_LEN PQBLE_CONFIRM_LEN
#endif

#define PQBLE_MAX_MSG_LEN \
	(PQBLE_CONFIRM_P_LEN > PQBLE_XWING_PK_LEN ? PQBLE_CONFIRM_P_LEN : PQBLE_XWING_PK_LEN)

enum pqble_msg_type {
	PQBLE_MSG_PK = 0x01,        /* P -> C: X-Wing encapsulation key (1216 B)      */
	PQBLE_MSG_CT = 0x02,        /* C -> P: X-Wing ciphertext (1120 B)             */
	PQBLE_MSG_CONFIRM_C = 0x03, /* C -> P: key confirmation over transcript       */
	PQBLE_MSG_CONFIRM_P = 0x04, /* P -> C: key confirmation over transcript       */
	PQBLE_MSG_START = 0x05,     /* C -> P: start a handshake, 4 B run id (LE)     */
	PQBLE_MSG_DUMMY_P2C = 0x10, /* Step 6 transport test, 1216 B                  */
	PQBLE_MSG_DUMMY_C2P = 0x11, /* Step 6 transport test, 1120 B                  */
	PQBLE_MSG_ABORT = 0x7f,     /* either way: 1 B reason (PQBLE_ABORT_*)         */
};

#define PQBLE_START_LEN 4

enum pqble_abort_reason {
	PQBLE_ABORT_TIMEOUT = 1,   /* expected message did not arrive in time      */
	PQBLE_ABORT_FRAMING = 2,   /* reassembly error (seq/len/type/overflow)     */
	PQBLE_ABORT_UNEXPECTED = 3,/* wrong message type or length for this state  */
	PQBLE_ABORT_PK_INVALID = 4,/* encapsulation key failed the FIPS 203 check  */
	PQBLE_ABORT_CONFIRM = 5,   /* key confirmation tag mismatch                */
	PQBLE_ABORT_INTERNAL = 6,
	PQBLE_ABORT_AUTH = 7,      /* peer signature did not verify                */
};

#define PQBLE_HS_TIMEOUT_MS 10000

#ifdef BT_CONN_LE_PHY_PARAM_1M
/* Pin the PHY for this connection on both TX and RX (see CONFIG_PQBLE_PHY_2M). */
static inline int pqble_pin_phy(struct bt_conn *conn)
{
	static const struct bt_conn_le_phy_param p1m = {
		.options = BT_CONN_LE_PHY_OPT_NONE,
		.pref_tx_phy = BT_GAP_LE_PHY_1M,
		.pref_rx_phy = BT_GAP_LE_PHY_1M,
	};
	static const struct bt_conn_le_phy_param p2m = {
		.options = BT_CONN_LE_PHY_OPT_NONE,
		.pref_tx_phy = BT_GAP_LE_PHY_2M,
		.pref_rx_phy = BT_GAP_LE_PHY_2M,
	};

	return bt_conn_le_phy_update(conn, IS_ENABLED(CONFIG_PQBLE_PHY_2M) ? &p2m : &p1m);
}
#endif

/* Bytes per GATT value actually used: min(configured fragment size, ATT_MTU - 3). */
static inline uint16_t pqble_frag_size(uint16_t att_mtu, uint16_t configured)
{
	uint16_t max = att_mtu - 3;

	return (configured == 0 || configured > max) ? max : configured;
}

static inline void pqble_put_hdr(uint8_t *p, uint8_t type, uint8_t seq, uint16_t total)
{
	p[0] = type;
	p[1] = seq;
	p[2] = (uint8_t)(total & 0xff);
	p[3] = (uint8_t)(total >> 8);
}

static inline uint16_t pqble_hdr_total(const uint8_t *p)
{
	return (uint16_t)(p[2] | (p[3] << 8));
}

/* Deterministic dummy payload so both sides can verify without sharing data. */
static inline uint8_t pqble_dummy_byte(uint8_t type, size_t i)
{
	return (uint8_t)((i * 31u + type * 7u + (i >> 8)) & 0xff);
}

/* Simple 32-bit FNV-1a checksum for transport tests. */
static inline uint32_t pqble_fnv1a(const uint8_t *d, size_t n)
{
	uint32_t h = 2166136261u;
	for (size_t i = 0; i < n; i++) {
		h ^= d[i];
		h *= 16777619u;
	}
	return h;
}

/* --- reassembly (one static instance per direction) --- */
enum pqble_rx_status {
	PQBLE_RX_MORE = 0,
	PQBLE_RX_DONE = 1,
	PQBLE_RX_ERR_SHORT = -1,
	PQBLE_RX_ERR_LEN = -2,
	PQBLE_RX_ERR_SEQ = -3,
	PQBLE_RX_ERR_TYPE = -4,
	PQBLE_RX_ERR_OVERFLOW = -5,
};

struct pqble_rx {
	uint8_t buf[PQBLE_MAX_MSG_LEN];
	uint16_t total;
	uint16_t got;
	uint8_t type;
	uint8_t next_seq;
	uint8_t active;
};

static inline void pqble_rx_reset(struct pqble_rx *rx)
{
	rx->total = 0;
	rx->got = 0;
	rx->type = 0;
	rx->next_seq = 0;
	rx->active = 0;
}

static inline int pqble_rx_feed(struct pqble_rx *rx, const uint8_t *pdu, uint16_t len)
{
	if (len < PQBLE_FRAG_HDR_LEN) {
		pqble_rx_reset(rx);
		return PQBLE_RX_ERR_SHORT;
	}
	uint8_t type = pdu[0], seq = pdu[1];
	uint16_t total = pqble_hdr_total(pdu);
	uint16_t plen = len - PQBLE_FRAG_HDR_LEN;

	if (!rx->active) {
		if (seq != 0) {
			return PQBLE_RX_ERR_SEQ;
		}
		if (total == 0 || total > PQBLE_MAX_MSG_LEN) {
			return PQBLE_RX_ERR_LEN;
		}
		rx->active = 1;
		rx->type = type;
		rx->total = total;
		rx->got = 0;
		rx->next_seq = 0;
	}
	if (type != rx->type || total != rx->total) {
		pqble_rx_reset(rx);
		return PQBLE_RX_ERR_TYPE;
	}
	if (seq != rx->next_seq) {
		pqble_rx_reset(rx);
		return PQBLE_RX_ERR_SEQ;
	}
	if ((uint32_t)rx->got + plen > rx->total) {
		pqble_rx_reset(rx);
		return PQBLE_RX_ERR_OVERFLOW;
	}
	for (uint16_t i = 0; i < plen; i++) {
		rx->buf[rx->got + i] = pdu[PQBLE_FRAG_HDR_LEN + i];
	}
	rx->got += plen;
	rx->next_seq++;
	if (rx->got == rx->total) {
		rx->active = 0;
		return PQBLE_RX_DONE;
	}
	return PQBLE_RX_MORE;
}

#endif /* PQBLE_PROTO_H_ */
