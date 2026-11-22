#ifndef MINIOS_IWL_RX_H
#define MINIOS_IWL_RX_H

#include "iwl_trans.h"

/*
 * Legacy FH Rx queue 0, used by the 9000 family.  The queue has to be live
 * before the INIT image is released, otherwise the firmware can transmit the
 * ALIVE notification before the host has a buffer for it.
 */
/* Allocate tables only; gen2 firmware configures RFH after boot. */
int iwl_rx_prepare(const struct iwl_dev *d);
int iwl_rx_init(const struct iwl_dev *d);
int iwl_rx_wait_alive(const struct iwl_dev *d, unsigned int timeout_ms);
/* SKU ID from the last ALIVE notification; returns 0 if captured. */
int iwl_rx_alive_sku(iwl_u32 sku[3]);
int iwl_rx_wait_echo(const struct iwl_dev *d, unsigned int timeout_ms);
int iwl_rx_wait_nvm(const struct iwl_dev *d, unsigned int timeout_ms);
int iwl_rx_wait_tx_ant(const struct iwl_dev *d, unsigned int timeout_ms);
int iwl_rx_wait_smem(const struct iwl_dev *d, unsigned int timeout_ms);
void iwl_rx_fini(const struct iwl_dev *d);

/* Physical addresses of the free-RBD, used-RBD and status tables. */
int iwl_rx_dma(const struct iwl_dev *d, unsigned long long *free_rbd,
               unsigned long long *used_rbd,
               unsigned long long *status);

#endif /* MINIOS_IWL_RX_H */
