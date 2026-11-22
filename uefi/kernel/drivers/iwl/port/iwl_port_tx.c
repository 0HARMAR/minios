/*
 * iwl_port_tx.c - Linux gen2 command-queue port (A2).
 *
 * SPDX-License-Identifier: GPL-2.0
 *
 * Ported from Linux drivers/net/wireless/intel/iwlwifi/pcie/tx-gen2.c
 * (iwl_pcie_gen2_enqueue_hcmd) and pcie/tx.c (iwl_txq_gen2_init).
 *
 * This module is intentionally standalone: it is built but not called by
 * the current bring-up path until A1/A2 are complete.
 */
#include "iwl_port.h"

#include "dma.h"
#include "log.h"
#include "string.h"

#define IWL_PORT_TFD_BYTES       (IWL_PORT_TFD_SIZE * IWL_PORT_TFD_ENTRIES)
#define IWL_PORT_FIRST_TB_BYTES  (IWL_PORT_FIRST_TB_ALIGN * IWL_PORT_TFD_ENTRIES)
#define IWL_PORT_CMD_SLOTS       4u
#define IWL_PORT_CMD_SLOT_BYTES  4096u
#define IWL_PORT_CMD_BYTES       (IWL_PORT_CMD_SLOTS * IWL_PORT_CMD_SLOT_BYTES)
#define IWL_PORT_INVALID_BYTES   256u

#define IWL_PORT_INVALID_CMD     0x06u
#define IWL_PORT_DEBUG_GROUP     0x0fu

static void iwl_port_init_invalid(struct iwl_port_tx *tx)
{
    struct iwl_port_cmd_header_wide *bad;
    unsigned int i;

    memset(tx->invalid, 0, IWL_PORT_INVALID_BYTES);
    bad = (struct iwl_port_cmd_header_wide *)tx->invalid;
    bad->cmd = IWL_PORT_INVALID_CMD;
    bad->group_id = IWL_PORT_DEBUG_GROUP;
    bad->sequence = 0xffffu;

    for (i = 0; i < IWL_PORT_TFD_ENTRIES; i++) {
        struct iwl_port_tfh_tfd *tfd =
            (struct iwl_port_tfh_tfd *)((unsigned char *)tx->tfds +
                                        i * IWL_PORT_TFD_SIZE);

        memset(tfd, 0, sizeof(*tfd));
        tfd->num_tbs = 1;
        tfd->tbs[0].tb_len = 8;
        tfd->tbs[0].addr = tx->invalid_phys;
    }
}

int iwl_port_tx_init(struct iwl_port_tx *tx)
{
    if (tx == (struct iwl_port_tx *)0)
        return -1;

    memset(tx, 0, sizeof(*tx));

    tx->tfds = dma_alloc(IWL_PORT_TFD_BYTES, 256, &tx->tfds_phys);
    tx->first_tb = dma_alloc(IWL_PORT_FIRST_TB_BYTES, IWL_PORT_FIRST_TB_ALIGN,
                             &tx->first_tb_phys);
    tx->cmd = dma_alloc(IWL_PORT_CMD_BYTES, 16, &tx->cmd_phys);
    tx->invalid = dma_alloc(IWL_PORT_INVALID_BYTES, 256, &tx->invalid_phys);
    if (tx->tfds == (void *)0 || tx->first_tb == (void *)0 ||
        tx->cmd == (void *)0 || tx->invalid == (void *)0) {
        klog("IWL_PORT: TX allocation failed\n");
        return -1;
    }

    memset(tx->tfds, 0, IWL_PORT_TFD_BYTES);
    memset(tx->first_tb, 0, IWL_PORT_FIRST_TB_BYTES);
    memset(tx->cmd, 0, IWL_PORT_CMD_BYTES);
    iwl_port_init_invalid(tx);
    dma_barrier();

    klog("IWL_PORT: TX tfd=0x%08x first=0x%08x cmd=0x%08x invalid=0x%08x\n",
         (unsigned int)tx->tfds_phys, (unsigned int)tx->first_tb_phys,
         (unsigned int)tx->cmd_phys, (unsigned int)tx->invalid_phys);
    return 0;
}

int iwl_port_tx_enqueue(const struct iwl_dev *d, struct iwl_port_tx *tx,
                        unsigned char cmd, unsigned char group,
                        const void *payload, unsigned int payload_len,
                        const char *name)
{
    struct iwl_port_cmd_header_wide *hdr;
    struct iwl_port_tfh_tfd *tfd;
    unsigned int total = sizeof(*hdr) + payload_len;
    unsigned int idx;
    unsigned int tb0;
    unsigned int slot;
    unsigned char *cmd_base;
    unsigned long long cmd_phys;
    unsigned long long first_phys;

    if (d == (const struct iwl_dev *)0 || tx == (struct iwl_port_tx *)0)
        return -1;
    if (total > IWL_PORT_CMD_SLOT_BYTES)
        return -1;

    idx = tx->wptr & (IWL_PORT_TFD_ENTRIES - 1u);
    slot = tx->slot;
    if (slot >= IWL_PORT_CMD_SLOTS)
        return -1;

    cmd_phys = tx->cmd_phys + slot * IWL_PORT_CMD_SLOT_BYTES;
    first_phys = tx->first_tb_phys + idx * IWL_PORT_FIRST_TB_ALIGN;
    cmd_base = (unsigned char *)tx->cmd + slot * IWL_PORT_CMD_SLOT_BYTES;

    memset(cmd_base, 0, IWL_PORT_CMD_SLOT_BYTES);
    hdr = (struct iwl_port_cmd_header_wide *)cmd_base;
    hdr->cmd = cmd;
    hdr->group_id = group;
    hdr->sequence = (unsigned short)idx;
    hdr->length = (unsigned short)payload_len;
    if (payload_len != 0u && payload != (const void *)0)
        memcpy(cmd_base + sizeof(*hdr), payload, payload_len);

    tb0 = total < IWL_PORT_FIRST_TB_SIZE ? total : IWL_PORT_FIRST_TB_SIZE;
    memcpy((unsigned char *)tx->first_tb + idx * IWL_PORT_FIRST_TB_ALIGN,
           cmd_base, tb0);

    tfd = (struct iwl_port_tfh_tfd *)((unsigned char *)tx->tfds +
                                      idx * IWL_PORT_TFD_SIZE);
    memset(tfd, 0, sizeof(*tfd));
    tfd->num_tbs = 1;
    tfd->tbs[0].tb_len = (unsigned short)tb0;
    tfd->tbs[0].addr = first_phys;
    if (total > tb0) {
        tfd->num_tbs = 2;
        tfd->tbs[1].tb_len = (unsigned short)(total - tb0);
        tfd->tbs[1].addr = cmd_phys + tb0;
    }

    dma_barrier();
    tx->wptr = (idx + 1u) & (IWL_PORT_TFD_ENTRIES - 1u);
    tx->slot = (slot + 1u) % IWL_PORT_CMD_SLOTS;
    iwl_write32(d, IWL_CSR_HBUS_TARG_WRPTR, (0u << 16) | tx->wptr);

    klog("IWL_PORT: %s cmd=0x%02x group=%u len=%u idx=%u tbs=%u wrptr=%u\n",
         name, cmd, group, total, idx, tfd->num_tbs, tx->wptr);
    return 0;
}
