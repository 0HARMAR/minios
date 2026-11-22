#ifndef MINIOS_IWL_PORT_RX_H
#define MINIOS_IWL_PORT_RX_H

#include "iwl_trans.h"

struct iwl_dev;

int iwl_port_rx_prepare(const struct iwl_dev *d);
int iwl_port_rx_dma(const struct iwl_dev *d, unsigned long long *free_rbd,
                    unsigned long long *used_rbd,
                    unsigned long long *status);
int iwl_port_rx_wait_alive(const struct iwl_dev *d, unsigned int timeout_ms);
int iwl_port_rx_wait_smem(const struct iwl_dev *d, unsigned int timeout_ms);
void iwl_port_rx_fini(const struct iwl_dev *d);

#endif
