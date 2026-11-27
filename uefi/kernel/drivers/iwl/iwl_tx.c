// SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
// Portions derived from Linux drivers/net/wireless/intel/iwlwifi
// (Copyright (C) Intel Corporation), used under BSD-3-Clause.

/*
 * iwl_tx.c - gen2 command (TFD) queue allocation.
 *
 * Port of iwl_txq_gen2_init()/iwl_pcie_txq_alloc()/iwl_txq_set_tfd_invalid_gen2()
 * and iwl_pcie_alloc_invalid_tx_cmd().  The TFD slot is 256 bytes for 22000 and
 * the command queue is IWL_CMD_QUEUE_SIZE (32) slots.
 */
#include "iwl_drv.h"
#include "log.h"
#include "string.h"

#include "iwl_fh.h"
#include "cmdhdr.h"
#include "commands.h"

#define IWL_INVALID_WR_PTR_CMD 0x6
#define IWL_DEBUG_GROUP        0xf
#define IWL_CMD_BUF_SIZE       4096
#define IWL_FIRST_TB_SIZE      20
#define IWL_FIRST_TB_ALIGN     64

char iwl_tfd_size_check[sizeof(struct iwl_tfh_tfd) == IWL_TFD_SIZE ? 1 : -1];

struct iwl_tfh_tfd *iwl_tx_tfd(u32 idx)
{
    return (struct iwl_tfh_tfd *)(iwl.tx.tfds + idx * IWL_TFD_SIZE);
}

static void tx_set_tfd_invalid(u32 idx)
{
    struct iwl_tfh_tfd *tfd = iwl_tx_tfd(idx);

    memset(tfd, 0, IWL_TFD_SIZE);
    tfd->num_tbs = 0;
    tfd->tbs[0].tb_len = cpu_to_le16(sizeof(struct iwl_cmd_header_wide));
    tfd->tbs[0].addr = cpu_to_le64(iwl.tx.invalid_cmd_dma);
    tfd->num_tbs = cpu_to_le16(1);
}

int iwl_tx_alloc(void)
{
    struct iwl_cmd_header_wide *bad;
    u32 i;

    iwl.tx.tfds = dma_alloc(IWL_CMD_QUEUE_SIZE * IWL_TFD_SIZE, 4096,
                            &iwl.tx.tfds_dma);
    iwl.tx.invalid_cmd = dma_alloc(64, 64, &iwl.tx.invalid_cmd_dma);
    iwl.tx.cmd_bufs = dma_alloc(IWL_CMD_QUEUE_SIZE * IWL_CMD_BUF_SIZE, 4096,
                                &iwl.tx.cmd_bufs_dma);
    iwl.tx.first_tb = dma_alloc(IWL_CMD_QUEUE_SIZE * IWL_FIRST_TB_ALIGN, 64,
                                &iwl.tx.first_tb_dma);
    if (!iwl.tx.tfds || !iwl.tx.invalid_cmd || !iwl.tx.cmd_bufs ||
        !iwl.tx.first_tb) {
        klog("IWL: TX queue DMA alloc failed\n");
        return -1;
    }

    memset(iwl.tx.tfds, 0, IWL_CMD_QUEUE_SIZE * IWL_TFD_SIZE);
    memset(iwl.tx.cmd_bufs, 0, IWL_CMD_QUEUE_SIZE * IWL_CMD_BUF_SIZE);
    memset(iwl.tx.first_tb, 0, IWL_CMD_QUEUE_SIZE * IWL_FIRST_TB_ALIGN);

    bad = (struct iwl_cmd_header_wide *)iwl.tx.invalid_cmd;
    memset(bad, 0, 64);
    bad->cmd = IWL_INVALID_WR_PTR_CMD;
    bad->group_id = IWL_DEBUG_GROUP;
    bad->sequence = cpu_to_le16(0xffff);
    bad->length = cpu_to_le16(0);
    bad->version = 0;

    for (i = 0; i < IWL_CMD_QUEUE_SIZE; i++)
        tx_set_tfd_invalid(i);

    iwl.tx.write = 0;
    iwl.tx.read = 0;

    klog("IWL: cmd queue @0x%llx, %u x %u TFD, invalid cmd @0x%llx\n",
         iwl.tx.tfds_dma, IWL_CMD_QUEUE_SIZE, IWL_TFD_SIZE,
         iwl.tx.invalid_cmd_dma);

    return 0;
}
