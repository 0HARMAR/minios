/*
 * iwl_gen2.c - context-info boot for the Qu C0 / JF gen2 device.
 *
 * The 34F0 module is a 9560 RF on a Qu C0 CNVi MAC.  Linux therefore uses
 * the 22000 gen2 path, not the 9000 FH loader:
 *
 *   APM init -> RFH RX -> command queue -> context info -> kick CPU
 *
 * The firmware sections are copied to DRAM and referenced by the context
 * info block.  There is no FH service-channel DMA and no WFPM ownership
 * handshake in this path.
 */
#include "iwl_gen2.h"
#include "iwl_apm.h"
#include "iwl_csr.h"
#include "iwl_ctxt.h"
#include "iwl_fw.h"
#include "iwl_rx.h"
#include "iwl_trans.h"
#include "bootinfo.h"
#include "dma.h"
#include "delay.h"
#include "log.h"
#include "pci.h"
#include "string.h"

#define IWL_GEN2_UREG_CPU_INIT_RUN 0xA05C44u
#define IWL_GEN2_PRPH_MASK         0x000FFFFFu
#define IWL_GEN2_PRPH_READ_CMD     (3u << 24)

#define IWL_GEN2_TXQ_BYTES         0x8000u
#define IWL_GEN2_TXQ_ALIGN         256u
#define IWL_GEN2_CTXT_ALIGN        64u
#define IWL_GEN2_CTXT_DWS          4u

#define IWL_GEN2_RBD_CB_EXP        6u   /* 64 RBDs */
#define IWL_GEN2_RB_SIZE_4K        4u
#define IWL_GEN2_TXQ_CB_EXP        5u   /* TFD_QUEUE_CB_SIZE(256) */

struct iwl_gen2_piece {
    void *block;
    unsigned long long phys;
    unsigned int len;
};

static struct iwl_gen2_piece g_pieces[IWL_FW_MAX_SECTIONS];
static int g_piece_count;
static int g_gen2_seen;

static void iwl_gen2_prph_write(const struct iwl_dev *d, iwl_u32 addr,
                                iwl_u32 val)
{
    iwl_write32(d, IWL_CSR_HBUS_TARG_PRPH_WADDR,
                (addr & IWL_GEN2_PRPH_MASK) | IWL_GEN2_PRPH_READ_CMD);
    iwl_write32(d, IWL_CSR_HBUS_TARG_PRPH_WDAT, val);
}

static void iwl_gen2_write64(const struct iwl_dev *d, iwl_u32 addr,
                             unsigned long long val)
{
    iwl_write32(d, addr, (iwl_u32)val);
    iwl_write32(d, addr + 4u, (iwl_u32)(val >> 32));
}

static int iwl_gen2_alloc_piece(const unsigned char *data, unsigned int len)
{
    struct iwl_gen2_piece *p;
    unsigned long long phys = 0;
    unsigned int alloc_len = len != 0 ? len : 1u;

    if (g_piece_count >= IWL_FW_MAX_SECTIONS)
        return -1;

    p = &g_pieces[g_piece_count];
    p->block = dma_alloc(alloc_len, 64, &phys);
    if (p->block == (void *)0)
        return -1;
    if (len != 0)
        memcpy(p->block, data, len);
    p->phys = phys;
    p->len = len;
    g_piece_count++;
    return 0;
}

static int iwl_gen2_copy_image(const struct iwl_fw_image *img,
                               struct iwl_ctxt_info *ctxt)
{
    int sep1 = -1;
    int sep2 = -1;
    int lmac_cnt;
    int umac_cnt;
    int paging_cnt;
    int i;

    for (i = 0; i < img->count; i++) {
        if (img->sec[i].offset == IWL_FW_SEC_CPU1_CPU2_SEPARATOR)
            sep1 = i;
        else if (img->sec[i].offset == IWL_FW_SEC_PAGING_SEPARATOR)
            sep2 = i;
    }

    if (sep1 < 0 || sep2 < 0 || sep2 <= sep1) {
        klog("IWL: gen2 firmware separators missing (sep1=%d sep2=%d)\n",
             sep1, sep2);
        return -1;
    }

    lmac_cnt = sep1;
    umac_cnt = sep2 - sep1 - 1;
    paging_cnt = img->count - sep2 - 1;
    if (lmac_cnt <= 0 || umac_cnt <= 0 || paging_cnt <= 0 ||
        lmac_cnt > (int)IWL_CTXT_MAX_DRAM_ENTRY ||
        umac_cnt > (int)IWL_CTXT_MAX_DRAM_ENTRY ||
        paging_cnt > (int)IWL_CTXT_MAX_DRAM_ENTRY) {
        klog("IWL: gen2 bad section split lmac=%d umac=%d paging=%d\n",
             lmac_cnt, umac_cnt, paging_cnt);
        return -1;
    }

    g_piece_count = 0;

    for (i = 0; i < lmac_cnt; i++) {
        if (iwl_gen2_alloc_piece(img->sec[i].data, img->sec[i].length) != 0)
            return -1;
        ctxt->dram.lmac_img[i] = g_pieces[g_piece_count - 1].phys;
    }

    for (i = 0; i < umac_cnt; i++) {
        int idx = sep1 + 1 + i;

        if (iwl_gen2_alloc_piece(img->sec[idx].data,
                                 img->sec[idx].length) != 0)
            return -1;
        ctxt->dram.umac_img[i] = g_pieces[g_piece_count - 1].phys;
    }

    for (i = 0; i < paging_cnt; i++) {
        int idx = sep2 + 1 + i;

        if (iwl_gen2_alloc_piece(img->sec[idx].data,
                                 img->sec[idx].length) != 0)
            return -1;
        ctxt->dram.virtual_img[i] = g_pieces[g_piece_count - 1].phys;
    }

    klog("IWL: gen2 DRAM map lmac=%d umac=%d paging=%d pieces=%d\n",
         lmac_cnt, umac_cnt, paging_cnt, g_piece_count);
    return 0;
}

int iwl_gen2_hw_seen(void)
{
    return g_gen2_seen;
}

void iwl_gen2_probe(const struct minios_boot_info *bi)
{
    struct iwl_dev d;
    struct iwl_fw_image img;
    struct iwl_ctxt_info *ctxt;
    unsigned long long ctxt_phys = 0;
    unsigned long long txq_phys = 0;
    unsigned long long free_rbd = 0;
    unsigned long long used_rbd = 0;
    unsigned long long status = 0;
    unsigned int control_flags;
    iwl_u32 gp;
    unsigned short cmd;
    int sections;
    int rc;

    klog("IWL: gen2 context-info boot (Qu C0 / JF)\n");

    rc = iwl_dev_open(&d);
    if (rc == -2) {
        klog("IWL: 34F0/Qu not present; gen2 boot skipped\n");
        return;
    }
    if (rc != 0) {
        klog("IWL: gen2 device open failed rc=%d\n", rc);
        return;
    }
    g_gen2_seen = 1;

    gp = iwl_read32(&d, IWL_CSR_GP_CNTRL);
    klog("IWL: gen2 HW_REV=0x%08x GP_CNTRL=0x%08x\n", d.hw_rev, gp);
    if ((gp & (IWL_GP_CNTRL_INIT_DONE | IWL_GP_CNTRL_MAC_CLOCK_READY)) !=
        (IWL_GP_CNTRL_INIT_DONE | IWL_GP_CNTRL_MAC_CLOCK_READY)) {
        klog("IWL: gen2 skipped: APM not active\n");
        return;
    }

    cmd = pci_config_read16(d.bus, d.dev, d.func, 0x04);
    cmd |= 0x0006u;                 /* memory + bus master */
    pci_config_write16(d.bus, d.dev, d.func, 0x04, cmd);
    klog("IWL: gen2 PCI command=0x%04x (bus master enabled)\n",
         pci_config_read16(d.bus, d.dev, d.func, 0x04));

    if (iwl_rx_prepare(&d) != 0) {
        klog("IWL: gen2 RX prepare failed\n");
        return;
    }
    if (iwl_rx_dma(&d, &free_rbd, &used_rbd, &status) != 0) {
        klog("IWL: gen2 RX DMA addresses unavailable\n");
        return;
    }

    sections = iwl_fw_parse(bi, IWL_FW_TLV_SEC_RT, &img);
    if (sections <= 0) {
        klog("IWL: gen2 firmware parse failed rc=%d\n", sections);
        return;
    }
    klog("IWL: gen2 firmware sections=%d (TLV %u)\n",
         sections, IWL_FW_TLV_SEC_RT);

    ctxt = (struct iwl_ctxt_info *)dma_alloc(sizeof(*ctxt),
                                             IWL_GEN2_CTXT_ALIGN,
                                             &ctxt_phys);
    if (ctxt == (void *)0) {
        klog("IWL: gen2 context info allocation failed\n");
        return;
    }
    memset(ctxt, 0, sizeof(*ctxt));

    if (sizeof(*ctxt) != 1792u) {
        klog("IWL: gen2 context info size %u, expected 1792\n",
             (unsigned int)sizeof(*ctxt));
        return;
    }

    ctxt->version_mac_id = (unsigned short)(d.hw_rev & 0xFFFFu);
    ctxt->version_id = 0;
    ctxt->version_size = (unsigned short)(sizeof(*ctxt) / IWL_GEN2_CTXT_DWS);

    control_flags = IWL_CTXT_TFD_FORMAT_LONG;
    control_flags |= IWL_GEN2_RBD_CB_EXP << 4;
    control_flags |= IWL_GEN2_RB_SIZE_4K << 9;
    ctxt->control_flags = control_flags;

    ctxt->free_rbd_addr = free_rbd;
    ctxt->used_rbd_addr = used_rbd;
    ctxt->status_wr_ptr = status;

    ctxt->cmd_queue_addr = txq_phys;
    ctxt->cmd_queue_size = IWL_GEN2_TXQ_CB_EXP;

    if (iwl_gen2_copy_image(&img, ctxt) != 0) {
        klog("IWL: gen2 firmware DRAM copy failed\n");
        return;
    }

    /*
     * The command queue is not used before ALIVE.  Give the firmware a
     * valid, zeroed DMA block so the context-info pointer is never NULL.
     */
    {
        void *txq = dma_alloc(IWL_GEN2_TXQ_BYTES, IWL_GEN2_TXQ_ALIGN,
                              &txq_phys);
        if (txq == (void *)0) {
            klog("IWL: gen2 command queue allocation failed\n");
            return;
        }
        memset(txq, 0, IWL_GEN2_TXQ_BYTES);
        ctxt->cmd_queue_addr = txq_phys;
    }

    dma_barrier();

    if (iwl_grab_nic_access(&d) != 0) {
        klog("IWL: gen2 context write: NIC access failed\n");
        return;
    }
    iwl_gen2_write64(&d, IWL_CTXT_CSR_BA, ctxt_phys);
    iwl_gen2_prph_write(&d, IWL_GEN2_UREG_CPU_INIT_RUN, 1u);
    iwl_release_nic_access(&d);

    klog("IWL: gen2 context=0x%08llx control=0x%08x size=%u\n",
         ctxt_phys, control_flags, sizeof(*ctxt));
    klog("IWL: gen2 CPU kicked; waiting for ALIVE\n");

    if (iwl_rx_wait_alive(&d, 5000) == 0) {
        klog("IWL: gen2 ALIVE complete\n");
    } else {
        klog("IWL: gen2 ALIVE failed; device left untouched\n");
    }
}
