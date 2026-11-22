/*
 * iwl_port_rx.c - port-level RFH RX interface.
 *
 * SPDX-License-Identifier: GPL-2.0
 *
 * The allocation/handshake implementation is shared with the existing
 * gen2 RX code (iwl_rx.c), which was already derived from Linux
 * pcie/rx.c.  This file is the A-phase port boundary; B will move the
 * notification parsing into the port proper.
 */
#include "iwl_port_rx.h"

#include "iwl_rx.h"
#include "iwl_trans.h"

int iwl_port_rx_prepare(const struct iwl_dev *d)
{
    return iwl_rx_prepare(d);
}

int iwl_port_rx_dma(const struct iwl_dev *d, unsigned long long *free_rbd,
                    unsigned long long *used_rbd,
                    unsigned long long *status)
{
    return iwl_rx_dma(d, free_rbd, used_rbd, status);
}

int iwl_port_rx_wait_alive(const struct iwl_dev *d, unsigned int timeout_ms)
{
    return iwl_rx_wait_alive(d, timeout_ms);
}

int iwl_port_rx_wait_smem(const struct iwl_dev *d, unsigned int timeout_ms)
{
    return iwl_rx_wait_smem(d, timeout_ms);
}

void iwl_port_rx_fini(const struct iwl_dev *d)
{
    iwl_rx_fini(d);
}
