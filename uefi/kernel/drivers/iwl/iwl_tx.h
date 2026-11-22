#ifndef MINIOS_IWL_TX_H
#define MINIOS_IWL_TX_H

#include "iwl_trans.h"

/*
 * Qu gen2 host-command TFD queue.
 *
 * The context-info block points the firmware at this queue.  A 22000 TFD is
 * 256 bytes and IWL_CMD_QUEUE_SIZE is 32, so the command ring is one
 * contiguous 8 KiB DMA block (context hcmd_cfg size exponent 2).  Unused TFDs
 * point at a dummy invalid command, matching Linux's
 * iwl_txq_set_tfd_invalid_gen2().
 */
int iwl_tx_prepare(const struct iwl_dev *d);

/* Queue a legacy ECHO_CMD on host-command queue 0 and ring the doorbell. */
int iwl_tx_send_echo(const struct iwl_dev *d);

/* Queue the async Smart Fifo configuration Linux sends after ALIVE. */
int iwl_tx_send_sf_cfg(const struct iwl_dev *d);

/* Queue TX_ANT_CONFIGURATION_CMD, the first synchronous command in Linux. */
int iwl_tx_send_tx_ant(const struct iwl_dev *d, unsigned int valid_ant);

/* Queue SHARED_MEM_CFG (system group 0), which Linux sends before SF/TX_ANT. */
int iwl_tx_send_smem_cfg(const struct iwl_dev *d);

/* Queue an NVM_ACCESS_CMD read on host-command queue 0. */
int iwl_tx_send_nvm_read(const struct iwl_dev *d);

/* Physical base of the TFD queue written into context-info.hcmd_cfg. */
int iwl_tx_dma(const struct iwl_dev *d, unsigned long long *tfd_phys);

#endif /* MINIOS_IWL_TX_H */
