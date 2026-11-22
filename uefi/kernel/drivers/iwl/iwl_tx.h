#ifndef MINIOS_IWL_TX_H
#define MINIOS_IWL_TX_H

#include "iwl_trans.h"

/*
 * Qu gen2 host-command TFD queue.
 *
 * The context-info block points the firmware at this queue.  A 22000 TFD is
 * 256 bytes and the command queue has 256 entries, so the queue needs one
 * contiguous 64 KiB DMA block.  At this stage the queue is allocated and
 * zeroed but no command is enqueued yet; the next step is the first host
 * command and its response.
 */
int iwl_tx_prepare(const struct iwl_dev *d);

/* Physical base of the TFD queue written into context-info.hcmd_cfg. */
int iwl_tx_dma(const struct iwl_dev *d, unsigned long long *tfd_phys);

#endif /* MINIOS_IWL_TX_H */
