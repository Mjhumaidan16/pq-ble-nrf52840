# Static RAM breakdown, handshake firmware, cfg C (from `ram_report`, NCS v3.4.3, -Os)

Raw reports: `ram_report_peripheral_C.txt`, `ram_report_central_C.txt`. Bytes.
Stack "used" figures are run-time high-water marks from the same firmware (CONFIG_INIT_STACKS).

| Category | Item | Peripheral | Central |
|---|---|---:|---:|
| **Crypto working memory** | main thread stack (X-Wing runs here), reserved | 20,544 | 20,544 |
| | ... of which used at peak (high-water) | 15,056 | 13,992 |
| | X-Wing expanded decapsulation key + pk (`dk`) | 3,648 | – |
| | ciphertext buffer (`ct`) + encapsulation seed | – | 1,184 |
| | handshake state (transcript SHA3 ctx, keys, tags) | 408 | 408 |
| **App buffers** | outgoing fragment buffer | 247 | 247 |
| **Reassembly** | one static receive buffer (max message 1,216 B + state) | 1,224 | 1,224 |
| **BT host pools** | Bluetooth host total (HCI RX, ACL TX, ATT pools, conn, threads) | 16,276 | 16,364 |
| | ... HCI RX pool | 5,112 | 5,112 |
| | ... ACL TX pool | 2,960 | 2,960 |
| | ... ATT pool | 2,980 | 2,980 |
| **BT controller** | SoftDevice Controller memory pool | 6,826 | 6,856 |
| | MPSL (incl. work stack) | 1,312 | 1,312 |
| **Kernel / system** | ISR stack | 2,112 | 2,112 |
| | system work queue stack | 2,112 | 2,112 |
| | logging (buffer + thread) | 2,251 | 2,251 |
| | CC310 platform mutexes (linked by the SDK; CryptoCell not used for X-Wing) | 1,280 | 1,280 |
| | other / hidden symbols | ~9,000 | ~6,600 |
| **Total static RAM** | | **65,114** | **62,897** |

Notes
- Protocol-specific RAM (excluding the main stack): peripheral 3,648 + 408 + 247 + 1,224 = 5,527 B;
  central 1,184 + 408 + 247 + 1,224 = 3,063 B.
- The main stack is sized 20 KB; the measured peak is 15.1 KB (peripheral, keygen/decaps) and
  14.0 KB (central, encaps). About 16 KB would be enough with margin.
- Other thread high-water marks (both boards): BT RX WQ 576–616/1024, bt_tx_processor 356–500/768,
  sysworkq 304–456/2048, MPSL Work 352–360/1024, logging 496/768, idle 64/320.
- No heap (CONFIG_HEAP_MEM_POOL_SIZE=0).
