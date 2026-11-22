#ifndef MINIOS_IWL_PORT_H
#define MINIOS_IWL_PORT_H

/*
 * Linux-compatible subset for the Qu gen2 port.
 *
 * SPDX-License-Identifier: GPL-2.0
 *
 * This header deliberately mirrors the Linux iwlwifi ABI names used by
 * pcie/ctxt-info.c, pcie/tx-gen2.c and fw/api/txq.h.  The implementations
 * live in this directory and use the Mini-OS DMA/MMIO shims.
 */

#include "iwl_csr.h"
#include "iwl_trans.h"

struct iwl_fw_image;
struct minios_boot_info;

#define IWL_PORT_CMD_QUEUE_SIZE 32u
#define IWL_PORT_TFD_SIZE       256u
#define IWL_PORT_TFD_ENTRIES    IWL_PORT_CMD_QUEUE_SIZE
#define IWL_PORT_FIRST_TB_SIZE  20u
#define IWL_PORT_FIRST_TB_ALIGN 64u
#define IWL_PORT_CTXT_SIZE      1792u
#define IWL_PORT_MAX_DRAM_ENTRY 64u

struct iwl_port_cmd_header_wide {
    unsigned char cmd;
    unsigned char group_id;
    unsigned short sequence;
    unsigned short length;
    unsigned char reserved;
    unsigned char version;
} __attribute__((packed));

struct iwl_port_tfh_tb {
    unsigned short tb_len;
    unsigned long long addr;
} __attribute__((packed));

struct iwl_port_tfh_tfd {
    unsigned short num_tbs;
    struct iwl_port_tfh_tb tbs[25];
    unsigned int pad;
} __attribute__((packed));

struct iwl_port_ctxt_version {
    unsigned short mac_id;
    unsigned short version;
    unsigned short size;
    unsigned short reserved;
} __attribute__((packed));

struct iwl_port_ctxt_control {
    unsigned int control_flags;
    unsigned int reserved;
} __attribute__((packed));

struct iwl_port_ctxt_dram {
    unsigned long long umac_img[IWL_PORT_MAX_DRAM_ENTRY];
    unsigned long long lmac_img[IWL_PORT_MAX_DRAM_ENTRY];
    unsigned long long virtual_img[IWL_PORT_MAX_DRAM_ENTRY];
} __attribute__((packed));

struct iwl_port_ctxt {
    struct iwl_port_ctxt_version version;
    struct iwl_port_ctxt_control control;
    unsigned long long reserved0;
    unsigned long long free_rbd_addr;
    unsigned long long used_rbd_addr;
    unsigned long long status_wr_ptr;
    unsigned long long cmd_queue_addr;
    unsigned char cmd_queue_size;
    unsigned char hcmd_reserved[7];
    unsigned int reserved1[4];
    unsigned long long core_dump_addr;
    unsigned int core_dump_size;
    unsigned int dump_reserved;
    unsigned long long early_debug_addr;
    unsigned int early_debug_size;
    unsigned int edbg_reserved;
    unsigned long long platform_nvm_addr;
    unsigned int platform_nvm_size;
    unsigned int pnvm_reserved;
    unsigned int reserved2[16];
    struct iwl_port_ctxt_dram dram;
    unsigned int reserved3[16];
} __attribute__((packed));

struct iwl_port_tx {
    void *tfds;
    void *first_tb;
    void *cmd;
    void *invalid;
    unsigned long long tfds_phys;
    unsigned long long first_tb_phys;
    unsigned long long cmd_phys;
    unsigned long long invalid_phys;
    unsigned int wptr;
    unsigned int slot;
};

_Static_assert(sizeof(struct iwl_port_ctxt) == IWL_PORT_CTXT_SIZE,
               "iwl_port_ctxt must match BOOT_LOADER_CONTEXT_INFO_S");
_Static_assert(sizeof(struct iwl_port_tfh_tfd) == IWL_PORT_TFD_SIZE,
               "iwl_port_tfh_tfd must be 256 bytes");

/* A1/A2: transport */
int iwl_port_tx_init(struct iwl_port_tx *tx);
int iwl_port_tx_enqueue(const struct iwl_dev *d, struct iwl_port_tx *tx,
                        unsigned char cmd, unsigned char group,
                        const void *payload, unsigned int payload_len,
                        const char *name);
int iwl_port_ctxt_init(const struct iwl_dev *d,
                       const struct iwl_fw_image *img,
                       const struct iwl_port_tx *tx,
                       unsigned long long free_rbd,
                       unsigned long long used_rbd,
                       unsigned long long status,
                       unsigned long long *ctxt_phys);
int iwl_port_start_fw(const void *image, unsigned int image_len);

/* B: command layer */
int iwl_port_send_cmd(unsigned char cmd, unsigned char group,
                      const void *payload, unsigned int payload_len);
int iwl_port_wait_response(unsigned char cmd, unsigned char group,
                           unsigned int timeout_ms);

#endif /* MINIOS_IWL_PORT_H */

int iwl_port_probe(const struct minios_boot_info *bi);
int iwl_port_hw_seen(void);
