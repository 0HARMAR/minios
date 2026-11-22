// SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
// Portions derived from Linux drivers/net/wireless/intel/iwlwifi
// (Copyright (C) Intel Corporation), used under BSD-3-Clause.

/*
 * iwl_cfg.h - device configuration for the target Qu C0 (22000 family, JF).
 *
 * Derived from Linux drivers/net/wireless/intel/iwlwifi/cfg/22000.c and
 * cfg/rf-jf.c (SPDX: GPL-2.0 OR BSD-3-Clause, Copyright Intel).
 * Only the fields the Mini-OS driver needs are kept.
 */
#ifndef MINIOS_IWL_CFG_H
#define MINIOS_IWL_CFG_H

#include "iwl_compat.h"

struct iwl_base_params {
    u32 num_of_queues;
    u32 max_tfd_queue_size;
    u32 smem_offset;
    u32 smem_len;
    u32 mac_addr_from_csr;
    u32 eeprom_size;
    u32 min_umac_error_event_table;
    u32 dccm_offset;
    u32 dccm_len;
    u32 dccm2_offset;
    u32 dccm2_len;
    bool shadow_ram_support;
    bool shadow_reg_enable;
    bool apmg_not_supported;
};

struct iwl_mac_cfg {
    const char *name;
    u32 device_family;
    bool gen2;
    bool mq_rx_supported;
    bool integrated;
    u32 num_rbds;
    u32 xtal_latency;
    u32 ltr_delay;
    u32 ucode_api_min;
    u32 ucode_api_max;
    const struct iwl_base_params *base;
    const char *fw_name;
};

#define IWL_DEVICE_FAMILY_22000 22000

extern const struct iwl_mac_cfg iwl_qu_medium_latency_mac_cfg;

#endif /* MINIOS_IWL_CFG_H */
