/*
 * iwl_port_ctxt.c - Linux gen2 context-info port (A1).
 *
 * SPDX-License-Identifier: GPL-2.0
 *
 * Ported from Linux drivers/net/wireless/intel/iwlwifi/pcie/ctxt-info.c
 * and fw/api/ctxt-info.h.  It is standalone until the A1 transport switch.
 */
#include "iwl_port.h"

#include "fw/iwl_fw.h"
#include "iwl_apm.h"
#include "dma.h"
#include "log.h"
#include "string.h"

#define IWL_PORT_CTXT_CSR_BA   0x40u
#define IWL_PORT_UREG_CPU_RUN  0xA05C44u
#define IWL_PORT_PRPH_MASK      0x000FFFFFu
#define IWL_PORT_PRPH_WRITE_CMD (3u << 24)
#define IWL_PORT_MAX_PIECES    64u

#define IWL_PORT_CTXT_TFD_LONG 0x0100u
#define IWL_PORT_CTXT_RB_CB    6u
#define IWL_PORT_CTXT_RB_4K    4u

struct iwl_port_piece {
    void *block;
    unsigned long long phys;
    unsigned int len;
};

static struct iwl_port_piece g_pieces[IWL_PORT_MAX_PIECES];
static unsigned int g_piece_count;

static int iwl_port_alloc_piece(const void *data, unsigned int len)
{
    struct iwl_port_piece *p;

    if (g_piece_count >= IWL_PORT_MAX_PIECES)
        return -1;
    p = &g_pieces[g_piece_count];
    p->block = dma_alloc(len, 4, &p->phys);
    if (p->block == (void *)0)
        return -1;
    if (len != 0u)
        memcpy(p->block, data, len);
    p->len = len;
    g_piece_count++;
    return 0;
}

static void iwl_port_write64(const struct iwl_dev *d, unsigned int off,
                             unsigned long long value)
{
    iwl_write32(d, off, (unsigned int)value);
    iwl_write32(d, off + 4u, (unsigned int)(value >> 32));
}

static void iwl_port_prph_write(const struct iwl_dev *d, unsigned int addr,
                                unsigned int value)
{
    iwl_write32(d, IWL_CSR_HBUS_TARG_PRPH_WADDR,
                (addr & IWL_PORT_PRPH_MASK) | IWL_PORT_PRPH_WRITE_CMD);
    iwl_write32(d, IWL_CSR_HBUS_TARG_PRPH_WDAT, value);
}

int iwl_port_ctxt_init(const struct iwl_dev *d,
                       const struct iwl_fw_image *img,
                       const struct iwl_port_tx *tx,
                       unsigned long long free_rbd,
                       unsigned long long used_rbd,
                       unsigned long long status,
                       unsigned long long *ctxt_phys)
{
    struct iwl_port_ctxt *ctxt;
    int sep1 = -1;
    int sep2 = -1;
    int lmac_cnt;
    int umac_cnt;
    int paging_cnt;
    int i;
    unsigned int flags;

    if (d == (const struct iwl_dev *)0 || img == (const struct iwl_fw_image *)0 ||
        tx == (const struct iwl_port_tx *)0 ||
        ctxt_phys == (unsigned long long *)0)
        return -1;

    for (i = 0; i < img->count; i++) {
        if (img->sec[i].offset == IWL_FW_SEC_CPU1_CPU2_SEPARATOR)
            sep1 = i;
        else if (img->sec[i].offset == IWL_FW_SEC_PAGING_SEPARATOR)
            sep2 = i;
    }
    if (sep1 < 0 || sep2 < 0 || sep2 <= sep1)
        return -1;

    lmac_cnt = sep1;
    umac_cnt = sep2 - sep1 - 1;
    paging_cnt = img->count - sep2 - 1;
    if (lmac_cnt <= 0 || umac_cnt <= 0 || paging_cnt <= 0)
        return -1;
    if ((unsigned int)(lmac_cnt + umac_cnt + paging_cnt) >
        IWL_PORT_MAX_PIECES)
        return -1;

    ctxt = (struct iwl_port_ctxt *)dma_alloc(sizeof(*ctxt), 64, ctxt_phys);
    if (ctxt == (void *)0)
        return -1;
    memset(ctxt, 0, sizeof(*ctxt));

    ctxt->version.mac_id = (unsigned short)(d->hw_rev & 0xffffu);
    ctxt->version.version = 0;
    ctxt->version.size = (unsigned short)(sizeof(*ctxt) / 4u);

    flags = IWL_PORT_CTXT_TFD_LONG;
    flags |= IWL_PORT_CTXT_RB_CB << 4;
    flags |= IWL_PORT_CTXT_RB_4K << 9;
    ctxt->control.control_flags = flags;

    ctxt->free_rbd_addr = free_rbd;
    ctxt->used_rbd_addr = used_rbd;
    ctxt->status_wr_ptr = status;
    ctxt->cmd_queue_addr = tx->tfds_phys;
    ctxt->cmd_queue_size = 2; /* TFD_QUEUE_CB_SIZE(32) */

    g_piece_count = 0;
    for (i = 0; i < lmac_cnt; i++) {
        if (iwl_port_alloc_piece(img->sec[i].data,
                                 img->sec[i].length) != 0)
            return -1;
        ctxt->dram.lmac_img[i] = g_pieces[g_piece_count - 1].phys;
    }
    for (i = 0; i < umac_cnt; i++) {
        int idx = sep1 + 1 + i;

        if (iwl_port_alloc_piece(img->sec[idx].data,
                                 img->sec[idx].length) != 0)
            return -1;
        ctxt->dram.umac_img[i] = g_pieces[g_piece_count - 1].phys;
    }
    for (i = 0; i < paging_cnt; i++) {
        int idx = sep2 + 1 + i;

        if (iwl_port_alloc_piece(img->sec[idx].data,
                                 img->sec[idx].length) != 0)
            return -1;
        ctxt->dram.virtual_img[i] = g_pieces[g_piece_count - 1].phys;
    }

    dma_barrier();
    if (iwl_grab_nic_access((struct iwl_dev *)d) != 0)
        return -1;
    iwl_port_write64(d, IWL_PORT_CTXT_CSR_BA, *ctxt_phys);
    iwl_port_prph_write(d, IWL_PORT_UREG_CPU_RUN, 1u);
    iwl_release_nic_access((struct iwl_dev *)d);

    klog("IWL_PORT: ctxt=0x%08x lmac=%d umac=%d paging=%d cmd=0x%08x\n",
         (unsigned int)*ctxt_phys, lmac_cnt, umac_cnt, paging_cnt,
         (unsigned int)tx->tfds_phys);
    return 0;
}
