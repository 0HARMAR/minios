// SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
// Portions derived from Linux drivers/net/wireless/intel/iwlwifi
// (Copyright (C) Intel Corporation), used under BSD-3-Clause.

/*
 * iwl_cfg.c - Qu C0 medium latency / JF configuration.
 *
 * Values copied from Linux cfg/22000.c (iwl_22000_base,
 * iwl_qu_medium_latency_mac_cfg) and cfg/rf-jf.c (IWL_DEVICE_JF).
 * SPDX: GPL-2.0 OR BSD-3-Clause, Copyright Intel.
 */
#include "iwl_cfg.h"

static const struct iwl_base_params iwl_22000_base = {
    .num_of_queues = 512,
    .max_tfd_queue_size = 256,
    .shadow_ram_support = true,
    .shadow_reg_enable = true,
    .smem_offset = 0x400000,
    .smem_len = 0xD0000,
    .apmg_not_supported = true,
    .mac_addr_from_csr = 0x380,
    .min_umac_error_event_table = 0x400000,
    .dccm_offset = 0x800000,
    .dccm_len = 0x18000,
    .dccm2_offset = 0x880000,
    .dccm2_len = 0x8000,
};

const struct iwl_mac_cfg iwl_qu_medium_latency_mac_cfg = {
    .name = "Qu C0 JF (9560 CNVi)",
    .device_family = IWL_DEVICE_FAMILY_22000,
    .gen2 = true,
    .mq_rx_supported = true,
    .integrated = true,
    .num_rbds = 512,           /* IWL_NUM_RBDS_NON_HE */
    .xtal_latency = 1820,
    .ltr_delay = 2,            /* IWL_CFG_TRANS_LTR_DELAY_1820US */
    .ucode_api_min = 77,
    .ucode_api_max = 77,
    .base = &iwl_22000_base,
    .fw_name = "iwlwifi-Qu-c0-jf-b0-77.ucode",
};
