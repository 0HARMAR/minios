// SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
// Portions derived from Linux drivers/net/wireless/intel/iwlwifi
// (Copyright (C) Intel Corporation), used under BSD-3-Clause.

/*
 * iwl_ctxt.c - gen2 context-info construction and firmware self-load kick.
 *
 * Port of Linux pcie/ctxt-info.c (iwl_pcie_ctxt_info_alloc_dma,
 * iwl_pcie_init_fw_sec, iwl_pcie_ctxt_info_init) for Qu C0 (22000, gen2).
 * The context info is 1792 bytes and must stay below 4 GiB and 4 KiB aligned.
 */
#include "iwl_drv.h"
#include "log.h"
#include "string.h"

#include "iwl_csr.h"
#include "iwl_fh.h"
#include "iwl_prph.h"

#define IWL_CTXT_INFO_RB_CB_SIZE_SHIFT 4   /* IWL_CTXT_INFO_RB_CB_SIZE */
#define IWL_CTXT_INFO_TFD_FORMAT_LONG  0x0100U
#define IWL_RB_SIZE_4K                 4U

char iwl_ctxt_size_check[sizeof(struct iwl_context_info) == 1792 ? 1 : -1];

/*
 * iwl_pcie_ctxt_info_dma_alloc_coherent(): allocate below 4 GiB and retry
 * if the block would cross the 4 GiB boundary.
 */
static void *ctxt_dma_alloc(u32 len, u64 *phys)
{
    int i;
    void *block;

    for (i = 0; i < 3; i++) {
        block = dma_alloc(len, 4096, phys);
        if (!block)
            return (void *)0;
        if (*phys + len <= 0x100000000ULL)
            return block;
        dma_free(block, len);
    }

    return (void *)0;
}

static int ctxt_alloc_dram(const u8 *data, u32 len)
{
    u64 dma;
    void *block;

    if (iwl.dram_cnt >= IWL_MAX_DRAM) {
        klog("IWL: DRAM image table full\n");
        return -1;
    }

    block = ctxt_dma_alloc(len, &dma);
    if (!block) {
        klog("IWL: DMA alloc %u bytes failed\n", len);
        return -1;
    }

    memcpy(block, data, len);
    iwl.dram[iwl.dram_cnt] = (u8 *)block;
    iwl.dram_dma[iwl.dram_cnt] = dma;
    iwl.dram_size[iwl.dram_cnt] = len;
    iwl.dram_cnt++;

    return 0;
}

int iwl_ctxt_init(void)
{
    struct iwl_context_info *ci;
    u64 dma;
    u32 control;
    u32 cb_size;
    u32 i;

    ci = ctxt_dma_alloc(IWL_CTXT_INFO_SIZE, &dma);
    if (!ci) {
        klog("IWL: context-info DMA alloc failed\n");
        return -1;
    }
    memset(ci, 0, IWL_CTXT_INFO_SIZE);
    iwl.ctxt = ci;
    iwl.ctxt_dma = dma;

    ci->version.version = 0;
    ci->version.mac_id = cpu_to_le16((u16)iwl.hw_rev);
    ci->version.size = cpu_to_le16((u16)(IWL_CTXT_INFO_SIZE / 4));

    cb_size = ilog2(IWL_RX_QUEUE_SIZE);          /* 9 for 512 RBDs */
    control = IWL_CTXT_INFO_TFD_FORMAT_LONG;
    control |= (cb_size & 0xF) << IWL_CTXT_INFO_RB_CB_SIZE_SHIFT;
    control |= (IWL_RB_SIZE_4K & 0xF) << 9;
    ci->control.control_flags = cpu_to_le32(control);

    ci->rbd_cfg.free_rbd_addr = cpu_to_le64(iwl.rx.bd_dma);
    ci->rbd_cfg.used_rbd_addr = cpu_to_le64(iwl.rx.used_bd_dma);
    ci->rbd_cfg.status_wr_ptr = cpu_to_le64(iwl.rx.rb_stts_dma);

    ci->hcmd_cfg.cmd_queue_addr = cpu_to_le64(iwl.tx.tfds_dma);
    ci->hcmd_cfg.cmd_queue_size =
        (u8)TFD_QUEUE_CB_SIZE(IWL_CMD_QUEUE_SIZE);

    /* LMAC sections */
    for (i = 0; i < iwl.img.lmac_cnt; i++) {
        if (ctxt_alloc_dram(iwl.img.sec[i].data, iwl.img.sec[i].len))
            return -1;
        ci->dram.lmac_img[i] = cpu_to_le64(iwl.dram_dma[iwl.dram_cnt - 1]);
    }

    /* UMAC sections, skipping the CPU1/CPU2 separator */
    for (i = 0; i < iwl.img.umac_cnt; i++) {
        u32 idx = iwl.img.lmac_cnt + 1 + i;

        if (ctxt_alloc_dram(iwl.img.sec[idx].data, iwl.img.sec[idx].len))
            return -1;
        ci->dram.umac_img[i] = cpu_to_le64(iwl.dram_dma[iwl.dram_cnt - 1]);
    }

    /* paging sections, skipping both separators */
    for (i = 0; i < iwl.img.paging_cnt; i++) {
        u32 idx = iwl.img.lmac_cnt + iwl.img.umac_cnt + 2 + i;

        if (ctxt_alloc_dram(iwl.img.sec[idx].data, iwl.img.sec[idx].len))
            return -1;
        ci->dram.virtual_img[i] = cpu_to_le64(iwl.dram_dma[iwl.dram_cnt - 1]);
    }

    mmio_barrier();

    klog("IWL: ctxt info @0x%llx flags=0x%08x cb=%u hcmd@0x%llx size=%u\n",
         iwl.ctxt_dma, control, cb_size, iwl.tx.tfds_dma,
         ci->hcmd_cfg.cmd_queue_size);
    klog("IWL: dram images lmac=%u umac=%u paging=%u\n",
         iwl.img.lmac_cnt, iwl.img.umac_cnt, iwl.img.paging_cnt);

    /* ask for ALIVE + FH RX cause bits (polled in this stage) */
    iwl_write32(CSR_INT_MASK,
                CSR_INT_BIT_ALIVE | CSR_INT_BIT_FH_RX);

    /* Kick is done by the caller, exactly like iwl_trans_pcie_gen2_start_fw(). */
    iwl_write64(CSR_CTXT_INFO_BA, iwl.ctxt_dma);

    return 0;
}
