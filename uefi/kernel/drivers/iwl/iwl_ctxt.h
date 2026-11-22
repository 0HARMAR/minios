#ifndef MINIOS_IWL_CTXT_H
#define MINIOS_IWL_CTXT_H

/*
 * Minimal 22000/Qu context-info ABI, copied from
 * drivers/net/wireless/intel/iwlwifi/fw/api/ctxt-info.h.
 *
 * The context-info block is consumed by the boot ROM after the host writes
 * CSR_CTXT_INFO_BA.  It points at the RX tables, the command queue and the
 * firmware sections copied into DRAM.  Unlike the 9000 FH loader, gen2 does
 * not stream sections through FH service channel 9.
 */

#define IWL_CTXT_MAX_DRAM_ENTRY 64u
#define IWL_CTXT_CSR_BA         0x40u

#define IWL_CTXT_RB_CB_SIZE_MASK  0x00f0u
#define IWL_CTXT_TFD_FORMAT_LONG  0x0100u
#define IWL_CTXT_RB_SIZE_MASK     0x1e00u
#define IWL_CTXT_RB_SIZE_4K       0x4u

struct iwl_ctxt_dram {
    unsigned long long umac_img[IWL_CTXT_MAX_DRAM_ENTRY];
    unsigned long long lmac_img[IWL_CTXT_MAX_DRAM_ENTRY];
    unsigned long long virtual_img[IWL_CTXT_MAX_DRAM_ENTRY];
} __attribute__((packed));

struct iwl_ctxt_info {
    unsigned short version_mac_id;
    unsigned short version_id;
    unsigned short version_size;
    unsigned short version_reserved;

    unsigned int control_flags;
    unsigned int control_reserved;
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

    struct iwl_ctxt_dram dram;

    unsigned int reserved3[16];
} __attribute__((packed));

#endif /* MINIOS_IWL_CTXT_H */
