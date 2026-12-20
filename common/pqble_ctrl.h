/* pqble_ctrl.h - periodic control-loop workload (CONFIG_PQBLE_CTRL). See pqble_ctrl.c. */
#ifndef PQBLE_CTRL_H_
#define PQBLE_CTRL_H_

#include <stdint.h>

/* set to 1 by the handshake code while a handshake is in progress */
extern volatile int pqble_ctrl_hs_active;

int pqble_ctrl_start(void);
/* prints and resets the per-window statistics (CSV_L lines) */
void pqble_ctrl_report(uint32_t run);

#endif
