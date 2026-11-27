// SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
// Portions derived from Linux drivers/net/wireless/intel/iwlwifi
// (Copyright (C) Intel Corporation), used under BSD-3-Clause.

/*
 * iwl_drv.h - Mini-OS iwlwifi (Qu C0 / 22000 gen2) driver state.
 *
 * The register and firmware-ABI definitions under include/ and fw_api/ are
 * copied from Linux iwlwifi (SPDX: GPL-2.0 OR BSD-3-Clause, Copyright Intel).
 * This file and the .c files implement a trimmed, bare-metal gen2 transport.
 */
#ifndef MINIOS_IWL_DRV_H
#define MINIOS_IWL_DRV_H

#include "iwl_compat.h"
#include "iwl_cfg.h"
#include "iwl_ctxt.h"
#include "mmio.h"
#include "dma.h"

#define IWL_MAX_FW_SEC        128
#define IWL_MAX_DRAM          (3 * IWL_MAX_DRAM_ENTRY)
#define IWL_RX_QUEUE_SIZE     512
#define IWL_RX_BUF_SIZE       4096
#define IWL_RX_NUM_BUFS       (IWL_RX_QUEUE_SIZE - 1)
#define IWL_CMD_QUEUE_SIZE    32
#define IWL_TFD_SIZE          256

#define IWL_CTXT_INFO_SIZE    sizeof(struct iwl_context_info)
#define IWL_TIMEOUT_ALIVE_MS  5000
#define IWL_TIMEOUT_NIC_MS    25000

struct iwl_fw_sec {
    const u8 *data;
    u32 len;
    u32 offset;
};

struct iwl_fw_img {
    struct iwl_fw_sec sec[IWL_MAX_FW_SEC];
    u32 nsec;
    u32 lmac_cnt;
    u32 umac_cnt;
    u32 paging_cnt;
};

struct iwl_rx_ring {
    u8 *bd;                 /* 512 x __le64 free RBD entries  */
    u64 bd_dma;
    u8 *used_bd;            /* 512 x __le32 used-BD entries   */
    u64 used_bd_dma;
    u8 *rb_stts;            /* struct iwl_rb_status           */
    u64 rb_stts_dma;

    u8 *buf[IWL_RX_QUEUE_SIZE];
    u64 buf_dma[IWL_RX_QUEUE_SIZE];

    u32 write;
    u32 read;
    u32 write_actual;
    u32 closed;
};

struct iwl_txq {
    u8 *tfds;               /* 32 x 256-byte TFDs             */
    u64 tfds_dma;
    u8 *invalid_cmd;
    u64 invalid_cmd_dma;
    u8 *cmd_bufs;           /* 32 x 512-byte host commands    */
    u64 cmd_bufs_dma;
    u8 *first_tb;           /* 32 x 64-byte first-TB bufs     */
    u64 first_tb_dma;
    u32 write;
    u32 read;
};

struct iwl_rx_msg {
    u8 cmd;
    u8 group;
    u16 seq;
    u16 len;
    u8 data[2048];
};

struct iwl_dev {
    unsigned int bus;
    unsigned int dev;
    unsigned int fn;
    u64 bar0;
    u32 bar0_size;
    volatile u8 *mmio;

    u32 hw_rev;
    u32 hw_rf_id;
    u32 hw_if_config;
    u32 hw_rev_step;

    const struct iwl_mac_cfg *cfg;

    struct iwl_fw_img img;
    u32 fw_ver;
    u32 fw_build;
    u32 fw_api;
    u32 fw_size;
    u32 phy_config;
    bool has_phy_config;
    u32 api_flags[3];
    u32 capa_flags[4];
    const u8 *cmd_versions;      /* struct iwl_fw_cmd_version[] */
    u32 n_cmd_versions;
    u8 mac[6];
    u32 nvm_version;
    u32 nvm_flags;
    u32 mac_sku_flags;
    u32 tx_chains;
    u32 rx_chains;
    u32 nvm_lar;
    bool init_complete;

    struct iwl_rx_ring rx;
    struct iwl_txq tx;

    struct iwl_context_info *ctxt;
    u64 ctxt_dma;

    u8 *dram[IWL_MAX_DRAM];
    u64 dram_dma[IWL_MAX_DRAM];
    u32 dram_size[IWL_MAX_DRAM];
    u32 dram_cnt;
};

extern struct iwl_dev iwl;

/* register access (BAR0 MMIO, identity-mapped and uncached) */
static inline u32 iwl_read32(u32 ofs)
{
    return mmio_read32(iwl.mmio, ofs);
}

static inline void iwl_write32(u32 ofs, u32 val)
{
    mmio_write32(iwl.mmio, ofs, val);
}

static inline void iwl_set_bit(u32 ofs, u32 mask)
{
    iwl_write32(ofs, iwl_read32(ofs) | mask);
}

static inline void iwl_clear_bit(u32 ofs, u32 mask)
{
    iwl_write32(ofs, iwl_read32(ofs) & ~mask);
}

void iwl_write64(u32 ofs, u64 val);

/* PRPH access (grab/release NIC access) */
int iwl_grab_nic_access(void);
void iwl_release_nic_access(void);
u32 iwl_read_prph(u32 ofs);
void iwl_write_prph(u32 ofs, u32 val);
void iwl_set_bits_prph(u32 ofs, u32 mask);
void iwl_clear_bits_prph(u32 ofs, u32 mask);

/* firmware TLV parsing */
int iwl_fw_parse(const u8 *fw, u32 size);
void iwl_fw_split_sections(void);

/* context info + DRAM images */
int iwl_ctxt_init(void);

/* RX / TX rings */
int iwl_rx_alloc(void);
int iwl_rx_restock(void);
void iwl_rx_dump_alive(void);
int iwl_rx_wait_alive(u32 timeout_ms);
int iwl_rx_poll_msg(struct iwl_rx_msg *msg);
int iwl_tx_alloc(void);

/* host command path (Linux iwl_trans_send_cmd + gen2 enqueue_hcmd) */
int iwl_cmd_send_sync(u32 id, const void *payload, u16 len,
                      void *resp, u16 resp_max, u16 *resp_len);
int iwl_cmd_wait_init_complete(u32 timeout_ms);
int iwl_scan_run(void);

static inline int iwl_has_api(u32 id)
{
    return (iwl.api_flags[id / 32] >> (id % 32)) & 1;
}

static inline int iwl_has_capa(u32 id)
{
    return (iwl.capa_flags[id / 32] >> (id % 32)) & 1;
}

#define IWL_FW_CMD_VER_UNKNOWN 0xff

struct iwl_fw_cmd_version {
    u8 cmd;
    u8 group;
    u8 cmd_ver;
    u8 notif_ver;
} __packed;

/*
 * iwl_fw_lookup_cmd_ver(): a command passed with group 0 (legacy) is looked
 * up in the LONG_GROUP (1), exactly like Linux fw/img.c.
 */
static inline u8 iwl_fw_cmd_ver(u32 cmd_id, u8 def)
{
    u8 grp = (u8)((cmd_id >> 8) & 0xff);
    u8 cmd = (u8)(cmd_id & 0xff);
    u32 i;

    if (grp == 0)
        grp = 1;                 /* LONG_GROUP */
    if (!iwl.cmd_versions || !iwl.n_cmd_versions)
        return def;

    for (i = 0; i < iwl.n_cmd_versions; i++) {
        const struct iwl_fw_cmd_version *e =
            &((const struct iwl_fw_cmd_version *)iwl.cmd_versions)[i];

        if (e->group == grp && e->cmd == cmd) {
            if (e->cmd_ver == IWL_FW_CMD_VER_UNKNOWN)
                return def;
            return e->cmd_ver;
        }
    }
    return def;
}

/* hardware start (Linux _iwl_trans_pcie_start_hw) */
int iwl_hw_start(void);
int iwl_prepare_card_hw(void);
int iwl_apm_init(void);
int iwl_gen2_apm_init(void);
int iwl_trans_pcie_sw_reset(void);
int iwl_clear_persistence_bit(void);
int iwl_pcie_gen2_force_power_gating(void);
int iwl_is_rfkill_set(void);
void iwl_enable_rfkill_int(void);
int iwl_pcie_set_ltr(void);
void iwl_pcie_spin_for_iml(void);

/* program CSR_HW_IF_CONFIG radio fields from the firmware PHY_SKU TLV */
int iwl_apply_radio_config(void);

/* top-level probe, called from kernel.c */
int iwl_probe(const u8 *fw, u32 fw_size);

#endif /* MINIOS_IWL_DRV_H */
