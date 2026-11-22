/*
 * iwl_rx.c - MQ/RFH Rx queue and ALIVE handshake for the 9560.
 *
 * The 9560 advertises mq_rx_supported=true, so it does not use the legacy
 * FH channel 0 ring.  Its receive path is the 9000-series RFH (Receive FIFO
 * Handler): a 64-bit free-RBD table in DRAM, a 32-bit used-RBD completion
 * table, and the shared receive-buffer status block.
 *
 * We run the queue polled for bring-up.  MSI-X is disabled because there is
 * no cause-to-vector mapping yet, and an enabled FH cause would storm the
 * IDT.  The free RBD table is pre-filled with 56 buffers; the write-index
 * trigger is the last programming step before INIT is released.
 */
#include "iwl_rx.h"
#include "iwl_apm.h"
#include "iwl_csr.h"
#include "dma.h"
#include "delay.h"
#include "log.h"
#include "pci.h"
#include "string.h"

#define IWL_RX_RING_SIZE       64u
#define IWL_RX_READY_SIZE      56u
#define IWL_RX_FALLBACK_SIZE   32u
#define IWL_RX_FALLBACK_READY  24u
#define IWL_RX_BUF_SIZE        4096u
#define IWL_RX_STTS_SIZE       16u
#define IWL_RX_FREE_BD_SIZE    8u
#define IWL_RX_USED_BD_SIZE    4u

/* 9000-series RFH registers, all in PRPH space. */
#define IWL_RFH_Q0_FRBDCB_BA_LSB       0xA08000u
#define IWL_RFH_Q0_FRBDCB_WIDX         0xA08080u
#define IWL_RFH_Q0_FRBDCB_RIDX         0xA080C0u
#define IWL_RFH_Q0_URBDCB_BA_LSB       0xA08100u
#define IWL_RFH_Q0_URBDCB_WIDX         0xA08180u
#define IWL_RFH_Q0_URBD_STTS_WPTR_LSB  0xA08200u
#define IWL_RFH_RXF_DMA_CFG            0xA09820u
#define IWL_RFH_GEN_CFG                0xA09800u
#define IWL_RFH_RXF_RXQ_ACTIVE         0xA0980Cu
#define IWL_RFH_GEN_STATUS             0xA09808u

/* RFH_Q0_FRBDCB_WIDX_TRG is a host MMIO register, not PRPH. */
#define IWL_RFH_Q0_FRBDCB_WIDX_TRG     0x1C80u

#define IWL_RFH_DMA_EN                 0x80000000u
#define IWL_RFH_RB_SIZE_4K             (4u << 16)
#define IWL_RFH_MIN_RB_4_8             (3u << 24)
#define IWL_RFH_DROP_TOO_LARGE         0x04000000u
#define IWL_RFH_RBDCB_SIZE_64          (7u << 20)
#define IWL_RFH_RBDCB_SIZE_32          (5u << 20)
#define IWL_RFH_GEN_CFG_SNOOP          0x00000003u
#define IWL_RFH_RXQ_ACTIVE_Q0          0x00010001u

#define IWL_RFH_IDLE_MASK              0xE0000000u

#define IWL_REPLY_ALIVE                0x01u
#define IWL_ECHO_CMD                  0x03u
#define IWL_TX_ANT_CONFIGURATION_CMD 0x98u
#define IWL_ALIVE_STATUS_OK            0xCAFEu
#define IWL_RX_SENTINEL                0xA5A5A5A2u

#define IWL_MSIX_CAP_ID                0x11u
#define IWL_PRPH_ADDR_MASK             0x000FFFFFu
#define IWL_PRPH_READ_CMD              (3u << 24)

struct iwl_rb_status {
    unsigned short closed_rb_num;
    unsigned short closed_fr_num;
    unsigned short finished_rb_num;
    unsigned short finished_fr_num;
    iwl_u32 spare;
} __attribute__((packed));

struct iwl_rx_ring {
    void *bd;              /* 64-bit free RBD table */
    void *used;            /* 32-bit used/completion table */
    void *stts;
    void *bufs;
    iwl_u64 bd_phys;
    iwl_u64 used_phys;
    iwl_u64 stts_phys;
    iwl_u64 buf_phys;
    unsigned int n;
    unsigned int ready_count;
    unsigned int read;
    unsigned int alloc_size;
    int ready;
};

static struct iwl_rx_ring g_rx;
static iwl_u32 g_alive_sku[3];
static int g_alive_sku_valid;

int iwl_rx_alive_sku(iwl_u32 sku[3])
{
    if (sku == (iwl_u32 *)0 || !g_alive_sku_valid)
        return -1;
    sku[0] = g_alive_sku[0];
    sku[1] = g_alive_sku[1];
    sku[2] = g_alive_sku[2];
    return 0;
}

static void iwl_rx_disable_msix(const struct iwl_dev *d)
{
    int cap = pci_find_cap(d->bus, d->dev, d->func, IWL_MSIX_CAP_ID);
    unsigned short ctl;

    if (cap <= 0) {
        klog("IWL: MSI-X not present; polled Rx\n");
        return;
    }

    ctl = pci_config_read16(d->bus, d->dev, d->func,
                            (unsigned int)cap + 2u);
    ctl |= (unsigned short)(1u << 14);   /* mask all vectors */
    ctl &= (unsigned short)~(1u << 15);  /* function mask / disable */
    pci_config_write16(d->bus, d->dev, d->func,
                       (unsigned int)cap + 2u, ctl);
    klog("IWL: MSI-X disabled for polled Rx (cap=0x%02x ctl=0x%04x)\n",
         cap, pci_config_read16(d->bus, d->dev, d->func,
                                (unsigned int)cap + 2u));
}

static void iwl_rx_prph_write(const struct iwl_dev *d, iwl_u32 addr,
                              iwl_u32 val)
{
    iwl_write32(d, IWL_CSR_HBUS_TARG_PRPH_WADDR,
                (addr & IWL_PRPH_ADDR_MASK) | IWL_PRPH_READ_CMD);
    iwl_write32(d, IWL_CSR_HBUS_TARG_PRPH_WDAT, val);
}

static iwl_u32 iwl_rx_prph_read(const struct iwl_dev *d, iwl_u32 addr)
{
    iwl_write32(d, IWL_CSR_HBUS_TARG_PRPH_RADDR,
                (addr & IWL_PRPH_ADDR_MASK) | IWL_PRPH_READ_CMD);
    return iwl_read32(d, IWL_CSR_HBUS_TARG_PRPH_RDAT);
}

static void iwl_rx_prph_write64(const struct iwl_dev *d, iwl_u32 addr,
                                iwl_u64 val)
{
    iwl_rx_prph_write(d, addr, (iwl_u32)val);
    iwl_rx_prph_write(d, addr + 4u, (iwl_u32)(val >> 32));
}

static iwl_u32 iwl_rx_rbd_size_bits(unsigned int n)
{
    return (n == IWL_RX_RING_SIZE) ? IWL_RFH_RBDCB_SIZE_64
                                  : IWL_RFH_RBDCB_SIZE_32;
}

static int iwl_rx_alloc_ring(unsigned int n, unsigned int ready_count)
{
    volatile iwl_u64 *bd;
    unsigned long long phys;
    unsigned int i;

    memset(&g_rx, 0, sizeof(g_rx));

    g_rx.bd = dma_alloc(n * IWL_RX_FREE_BD_SIZE, 256, &g_rx.bd_phys);
    if (g_rx.bd == (void *)0)
        return -1;
    g_rx.used = dma_alloc(n * IWL_RX_USED_BD_SIZE, 256, &g_rx.used_phys);
    if (g_rx.used == (void *)0)
        goto fail;
    g_rx.stts = dma_alloc(IWL_RX_STTS_SIZE, 16, &g_rx.stts_phys);
    if (g_rx.stts == (void *)0)
        goto fail;
    g_rx.bufs = dma_alloc(n * IWL_RX_BUF_SIZE, IWL_RX_BUF_SIZE,
                          &g_rx.buf_phys);
    if (g_rx.bufs == (void *)0)
        goto fail;

    g_rx.n = n;
    g_rx.ready_count = ready_count;
    g_rx.alloc_size = n * IWL_RX_BUF_SIZE;
    g_rx.read = 0;
    bd = (volatile iwl_u64 *)g_rx.bd;
    for (i = 0; i < ready_count; i++) {
        phys = g_rx.buf_phys + (unsigned long long)i * IWL_RX_BUF_SIZE;
        bd[i] = (iwl_u64)phys;
    }
    dma_barrier();
    g_rx.ready = 1;
    return 0;

fail:
    if (g_rx.bd != (void *)0)
        dma_free(g_rx.bd, n * IWL_RX_FREE_BD_SIZE);
    if (g_rx.used != (void *)0)
        dma_free(g_rx.used, n * IWL_RX_USED_BD_SIZE);
    if (g_rx.stts != (void *)0)
        dma_free(g_rx.stts, IWL_RX_STTS_SIZE);
    memset(&g_rx, 0, sizeof(g_rx));
    return -1;
}

static void iwl_rx_free_ring(void)
{
    if (g_rx.bd != (void *)0)
        dma_free(g_rx.bd, g_rx.n * IWL_RX_FREE_BD_SIZE);
    if (g_rx.used != (void *)0)
        dma_free(g_rx.used, g_rx.n * IWL_RX_USED_BD_SIZE);
    if (g_rx.stts != (void *)0)
        dma_free(g_rx.stts, IWL_RX_STTS_SIZE);
    if (g_rx.bufs != (void *)0)
        dma_free(g_rx.bufs, g_rx.alloc_size);
    memset(&g_rx, 0, sizeof(g_rx));
}

static iwl_u32 iwl_rx_config(unsigned int n)
{
    return IWL_RFH_DMA_EN |
           IWL_RFH_RB_SIZE_4K |
           IWL_RFH_MIN_RB_4_8 |
           IWL_RFH_DROP_TOO_LARGE |
           iwl_rx_rbd_size_bits(n);
}

int iwl_rx_dma(const struct iwl_dev *d, unsigned long long *free_rbd,
               unsigned long long *used_rbd, unsigned long long *status)
{
    (void)d;
    if (!g_rx.ready || free_rbd == (unsigned long long *)0 ||
        used_rbd == (unsigned long long *)0 || status == (unsigned long long *)0)
        return -1;
    *free_rbd = g_rx.bd_phys;
    *used_rbd = g_rx.used_phys;
    *status = g_rx.stts_phys;
    return 0;
}

int iwl_rx_prepare(const struct iwl_dev *d)
{
    unsigned int n = IWL_RX_RING_SIZE;

    if (g_rx.ready)
        return 0;

    iwl_rx_disable_msix(d);

    if (iwl_rx_alloc_ring(n, IWL_RX_READY_SIZE) != 0) {
        n = IWL_RX_FALLBACK_SIZE;
        klog("IWL: Rx ring 64 buffers unavailable; retrying 32\n");
        if (iwl_rx_alloc_ring(n, IWL_RX_FALLBACK_READY) != 0) {
            klog("IWL: Rx ring allocation failed\n");
            return -1;
        }
    }

    /* The firmware owns RFH configuration on gen2; only the tables and the
     * interrupt mask have to exist before the context-info kick. */
    iwl_write32(d, IWL_CSR_INT, 0xFFFFFFFFu);
    iwl_write32(d, IWL_CSR_INT_MASK,
                IWL_CSR_INT_BIT_ALIVE |
                IWL_CSR_INT_BIT_FH_RX |
                IWL_CSR_INT_BIT_HW_ERR);
    iwl_write32(d, IWL_CSR_FH_INT_STATUS,
                IWL_CSR_FH_INT_RX_MASK | IWL_CSR_FH_INT_TX_MASK);

    klog("IWL: gen2 RX tables ready=%u bd=0x%08x used=0x%08x "
         "stts=0x%08x (RFH left to firmware)\n",
         g_rx.ready_count, (iwl_u32)g_rx.bd_phys,
         (iwl_u32)g_rx.used_phys, (iwl_u32)g_rx.stts_phys);
    return 0;
}

int iwl_rx_init(const struct iwl_dev *d)
{
    unsigned int n = IWL_RX_RING_SIZE;
    iwl_u32 cfg;
    iwl_u32 gen;
    iwl_u32 active;
    iwl_u32 status;

    if (g_rx.ready)
        return 0;

    iwl_rx_disable_msix(d);

    if (iwl_rx_alloc_ring(n, IWL_RX_READY_SIZE) != 0) {
        n = IWL_RX_FALLBACK_SIZE;
        klog("IWL: Rx ring 64 buffers unavailable; retrying 32\n");
        if (iwl_rx_alloc_ring(n, IWL_RX_FALLBACK_READY) != 0) {
            klog("IWL: Rx ring allocation failed\n");
            return -1;
        }
    }

    if (iwl_grab_nic_access((struct iwl_dev *)d) != 0) {
        iwl_rx_free_ring();
        return -1;
    }

    /*
     * Stop RFH DMA and disable queue 0 before replacing its DRAM tables.
     * The 9000 RFH does not expose the legacy FH_RCSR channel registers;
     * touching those on this part leaves PRPH in the 0xa5a5a5a2 error state.
     */
    iwl_rx_prph_write(d, IWL_RFH_RXF_DMA_CFG, 0);
    iwl_rx_prph_write(d, IWL_RFH_RXF_RXQ_ACTIVE, 0);
    delay_ms(1);

    status = iwl_rx_prph_read(d, IWL_RFH_GEN_STATUS);
    if (status == IWL_RX_SENTINEL) {
        klog("IWL: RFH inaccessible before init (GEN_STATUS=0x%08x)\n",
             status);
        iwl_release_nic_access((struct iwl_dev *)d);
        iwl_rx_free_ring();
        return -1;
    }

    iwl_rx_prph_write64(d, IWL_RFH_Q0_FRBDCB_BA_LSB, g_rx.bd_phys);
    iwl_rx_prph_write64(d, IWL_RFH_Q0_URBDCB_BA_LSB, g_rx.used_phys);
    iwl_rx_prph_write64(d, IWL_RFH_Q0_URBD_STTS_WPTR_LSB, g_rx.stts_phys);

    iwl_rx_prph_write(d, IWL_RFH_Q0_FRBDCB_WIDX, 0);
    iwl_rx_prph_write(d, IWL_RFH_Q0_FRBDCB_RIDX, 0);
    iwl_rx_prph_write(d, IWL_RFH_Q0_URBDCB_WIDX, 0);

    cfg = iwl_rx_config(n);
    gen = IWL_RFH_GEN_CFG_SNOOP;
    active = IWL_RFH_RXQ_ACTIVE_Q0;

    iwl_rx_prph_write(d, IWL_RFH_RXF_DMA_CFG, cfg);
    iwl_rx_prph_write(d, IWL_RFH_GEN_CFG, gen);
    iwl_rx_prph_write(d, IWL_RFH_RXF_RXQ_ACTIVE, active);
    delay_ms(1);

    cfg = iwl_rx_prph_read(d, IWL_RFH_RXF_DMA_CFG);
    gen = iwl_rx_prph_read(d, IWL_RFH_GEN_CFG);
    active = iwl_rx_prph_read(d, IWL_RFH_RXF_RXQ_ACTIVE);
    iwl_release_nic_access((struct iwl_dev *)d);

    if (cfg == IWL_RX_SENTINEL || gen == IWL_RX_SENTINEL ||
        active == IWL_RX_SENTINEL) {
        klog("IWL: RFH still inaccessible cfg=0x%08x gen=0x%08x "
             "active=0x%08x\n", cfg, gen, active);
        iwl_rx_free_ring();
        return -1;
    }

    /* The RFH free-index trigger is a host MMIO register. */
    iwl_write32(d, IWL_RFH_Q0_FRBDCB_WIDX_TRG, g_rx.ready_count);

    iwl_write32(d, IWL_CSR_INT, 0xFFFFFFFFu);
    iwl_write32(d, IWL_CSR_INT_MASK,
                IWL_CSR_INT_BIT_ALIVE |
                IWL_CSR_INT_BIT_FH_RX |
                IWL_CSR_INT_BIT_FH_TX |
                IWL_CSR_INT_BIT_HW_ERR);
    iwl_write32(d, IWL_CSR_FH_INT_STATUS,
                IWL_CSR_FH_INT_RX_MASK | IWL_CSR_FH_INT_TX_MASK);

    klog("IWL: RFH/MQ ring %u x %u B ready=%u bd=0x%08x used=0x%08x "
         "stts=0x%08x buf=0x%08x\n",
         n, IWL_RX_BUF_SIZE, g_rx.ready_count, (iwl_u32)g_rx.bd_phys,
         (iwl_u32)g_rx.used_phys, (iwl_u32)g_rx.stts_phys,
         (iwl_u32)g_rx.buf_phys);
    klog("IWL: RFH cfg=0x%08x gen=0x%08x active=0x%08x wptr=%u "
         "CSR_INT_MASK=0x%08x\n",
         cfg, gen, active, g_rx.ready_count,
         iwl_read32(d, IWL_CSR_INT_MASK));

    return 0;
}

static int iwl_rx_handle_packet(const struct iwl_dev *d, const unsigned char *p,
                                int *alive, int *echo, int *nvm, int *tx_ant,
                                int *smem)
{
    iwl_u32 raw = *(const volatile iwl_u32 *)p;
    unsigned int len = raw & 0x00003FFFu;
    unsigned char cmd = p[4];
    unsigned char group = p[5];
    unsigned short seq = (unsigned short)(p[6] | (p[7] << 8));
    unsigned short status;
    iwl_u32 major;
    iwl_u32 minor;
    unsigned char subtype;
    unsigned char type;
    iwl_u32 sku0, sku1, sku2;
    unsigned short flags;

    (void)d;

    if (len < 8 || len > IWL_RX_BUF_SIZE) {
        klog("IWL: Rx packet invalid len=%u raw=0x%08x\n", len, raw);
        return 0;
    }

    klog("IWL: Rx packet len=%u cmd=0x%02x group=%u seq=0x%04x\n",
         len, cmd, group, seq);

    if (cmd == 0x00 && group == 0) {
        klog("IWL: SHARED_MEM_CFG response len=%u\n", len);
        *smem = 1;
        return 0;
    }

    if (cmd == IWL_NVM_ACCESS_CMD) {
        unsigned int off, rlen, rtype, status;

        if (len < 16) {
            klog("IWL: NVM response too short: len=%u\n", len);
        } else {
            off = (unsigned int)p[8] | ((unsigned int)p[9] << 8);
            rlen = (unsigned int)p[10] | ((unsigned int)p[11] << 8);
            rtype = (unsigned int)p[12] | ((unsigned int)p[13] << 8);
            status = (unsigned int)p[14] | ((unsigned int)p[15] << 8);
            klog("IWL: NVM response off=%u len=%u type=%u status=%u "
                 "data=%02x %02x %02x %02x\n",
                 off, rlen, rtype, status, p[16], p[17], p[18], p[19]);
        }
        *nvm = 1;
        return 0;
    }

    if (cmd == IWL_TX_ANT_CONFIGURATION_CMD) {
        klog("IWL: TX_ANT_CONFIGURATION response len=%u\n", len);
        *tx_ant = 1;
        return 0;
    }

    if (cmd == IWL_ECHO_CMD) {
        if (len >= 16) {
            klog("IWL: ECHO response payload=%c%c%c%c\n",
                 p[8], p[9], p[10], p[11]);
        }
        *echo = 1;
        return 0;
    }

    if (cmd != IWL_REPLY_ALIVE)
        return 0;

    status = (unsigned short)(p[8] | (p[9] << 8));
    if (status != IWL_ALIVE_STATUS_OK) {
        klog("IWL: ALIVE bad status=0x%04x\n", status);
        return 0;
    }

    major = (iwl_u32)p[12] | ((iwl_u32)p[13] << 8) |
            ((iwl_u32)p[14] << 16) | ((iwl_u32)p[15] << 24);
    minor = (iwl_u32)p[16] | ((iwl_u32)p[17] << 8) |
            ((iwl_u32)p[18] << 16) | ((iwl_u32)p[19] << 24);
    subtype = p[20];
    type = p[21];
    flags = (unsigned short)(p[10] | (p[11] << 8));
    sku0 = sku1 = sku2 = 0;
    if (len >= 136u) {
        sku0 = (iwl_u32)p[124] | ((iwl_u32)p[125] << 8) |
               ((iwl_u32)p[126] << 16) | ((iwl_u32)p[127] << 24);
        sku1 = (iwl_u32)p[128] | ((iwl_u32)p[129] << 8) |
               ((iwl_u32)p[130] << 16) | ((iwl_u32)p[131] << 24);
        sku2 = (iwl_u32)p[132] | ((iwl_u32)p[133] << 8) |
               ((iwl_u32)p[134] << 16) | ((iwl_u32)p[135] << 24);
        g_alive_sku[0] = sku0;
        g_alive_sku[1] = sku1;
        g_alive_sku[2] = sku2;
        g_alive_sku_valid = 1;
        klog("IWL: ALIVE status=0x%04x flags=0x%04x lmac=%u.%u type=%u subtype=%u sku=%08x/%08x/%08x\n",
             status, flags, major, minor, type, subtype, sku0, sku1, sku2);
    } else {
        klog("IWL: ALIVE status=0x%04x flags=0x%04x lmac=%u.%u type=%u subtype=%u (short len=%u)\n",
             status, flags, major, minor, type, subtype, len);
    }
    *alive = 1;
    return 0;
}

int iwl_rx_wait_alive(const struct iwl_dev *d, unsigned int timeout_ms)
{
    unsigned int elapsed;
    unsigned int closed;
    unsigned int inta;
    int alive = 0;
    int echo = 0;
    int nvm = 0;
    int tx_ant = 0;
    int smem = 0;
    int saw_int = 0;
    int restocked = 0;

    if (!g_rx.ready)
        return -1;

    klog("IWL: waiting for ALIVE on RFH queue 0 (timeout=%u ms)\n",
         timeout_ms);

    for (elapsed = 0; elapsed < timeout_ms; elapsed++) {
        dma_barrier();
        closed = ((const volatile struct iwl_rb_status *)g_rx.stts)->closed_rb_num;
        closed &= (g_rx.n - 1u);

        while (g_rx.read != closed) {
            const unsigned char *buf =
                (const unsigned char *)g_rx.bufs +
                (unsigned long long)g_rx.read * IWL_RX_BUF_SIZE;

            iwl_rx_handle_packet(d, buf, &alive, &echo, &nvm, &tx_ant, &smem);
            g_rx.read = (g_rx.read + 1u) & (g_rx.n - 1u);
            if (alive)
                break;
        }
        if (alive)
            break;

        inta = iwl_read32(d, IWL_CSR_INT);
        if ((inta & IWL_CSR_INT_BIT_HW_ERR) != 0) {
            klog("IWL: HW error while waiting ALIVE (CSR_INT=0x%08x)\n",
                 inta);
            iwl_write32(d, IWL_CSR_INT, IWL_CSR_INT_BIT_HW_ERR);
        }
        if ((inta & (IWL_CSR_INT_BIT_ALIVE | IWL_CSR_INT_BIT_FH_RX)) != 0) {
            if (!saw_int) {
                klog("IWL: ALIVE/RX interrupt cause=0x%08x\n", inta);
                saw_int = 1;
            }

            /*
             * The firmware has now configured RFH.  Publish the RBDs that
             * iwl_rx_prepare() filled; without this write the ALIVE packet
             * stays queued and closed_rb_num never advances.
             */
            if ((inta & IWL_CSR_INT_BIT_ALIVE) != 0 && !restocked) {
                iwl_write32(d, IWL_RFH_Q0_FRBDCB_WIDX_TRG,
                            g_rx.ready_count & ~7u);
                klog("IWL: RFH restock wptr=%u\n",
                     g_rx.ready_count & ~7u);
                restocked = 1;
            }

            iwl_write32(d, IWL_CSR_INT,
                        inta & (IWL_CSR_INT_BIT_ALIVE |
                                IWL_CSR_INT_BIT_FH_RX));
            iwl_write32(d, IWL_CSR_FH_INT_STATUS,
                        IWL_CSR_FH_INT_RX_MASK);
        }
        delay_ms(1);
    }

    if (alive) {
        klog("IWL: ALIVE received after %u ms\n", elapsed);
        iwl_write32(d, IWL_CSR_INT_MASK,
                    IWL_CSR_INT_BIT_ALIVE |
                    IWL_CSR_INT_BIT_FH_RX |
                    IWL_CSR_INT_BIT_HW_ERR);
        return 0;
    }

    klog("IWL: ALIVE timeout after %u ms CSR_INT=0x%08x FH_INT=0x%08x "
         "closed=%u read=%u GP1=0x%08x GP2=0x%08x\n",
         timeout_ms, iwl_read32(d, IWL_CSR_INT),
         iwl_read32(d, IWL_CSR_FH_INT_STATUS),
         ((const volatile struct iwl_rb_status *)g_rx.stts)->closed_rb_num,
         g_rx.read, iwl_read32(d, IWL_CSR_UCODE_DRV_GP1),
         iwl_read32(d, IWL_CSR_UCODE_DRV_GP2));
    return -1;
}

int iwl_rx_wait_echo(const struct iwl_dev *d, unsigned int timeout_ms)
{
    unsigned int elapsed;
    unsigned int closed;
    unsigned int inta;
    int echo = 0;
    int nvm = 0;
    int alive = 0;
    int tx_ant = 0;
    int smem = 0;

    if (!g_rx.ready)
        return -1;

    klog("IWL: waiting for ECHO response (timeout=%u ms)\n", timeout_ms);

    for (elapsed = 0; elapsed < timeout_ms; elapsed++) {
        dma_barrier();
        closed = ((const volatile struct iwl_rb_status *)g_rx.stts)->closed_rb_num;
        closed &= (g_rx.n - 1u);

        while (g_rx.read != closed) {
            const unsigned char *buf =
                (const unsigned char *)g_rx.bufs +
                (unsigned long long)g_rx.read * IWL_RX_BUF_SIZE;

            iwl_rx_handle_packet(d, buf, &alive, &echo, &nvm, &tx_ant, &smem);
            g_rx.read = (g_rx.read + 1u) & (g_rx.n - 1u);
            if (echo)
                break;
        }
        if (echo)
            break;

        inta = iwl_read32(d, IWL_CSR_INT);
        if ((inta & IWL_CSR_INT_BIT_HW_ERR) != 0) {
            klog("IWL: HW error while waiting ECHO (CSR_INT=0x%08x)\n", inta);
            iwl_write32(d, IWL_CSR_INT, IWL_CSR_INT_BIT_HW_ERR);
        }
        if ((inta & IWL_CSR_INT_BIT_FH_RX) != 0) {
            iwl_write32(d, IWL_CSR_INT, IWL_CSR_INT_BIT_FH_RX);
            iwl_write32(d, IWL_CSR_FH_INT_STATUS, IWL_CSR_FH_INT_RX_MASK);
        }
        delay_ms(1);
    }

    if (echo) {
        klog("IWL: ECHO response received after %u ms\n", elapsed);
        return 0;
    }

    klog("IWL: ECHO timeout after %u ms CSR_INT=0x%08x FH_INT=0x%08x "
         "closed=%u read=%u GP1=0x%08x GP2=0x%08x\n",
         timeout_ms, iwl_read32(d, IWL_CSR_INT),
         iwl_read32(d, IWL_CSR_FH_INT_STATUS),
         ((const volatile struct iwl_rb_status *)g_rx.stts)->closed_rb_num,
         g_rx.read, iwl_read32(d, IWL_CSR_UCODE_DRV_GP1),
         iwl_read32(d, IWL_CSR_UCODE_DRV_GP2));
    return -1;
}


int iwl_rx_wait_nvm(const struct iwl_dev *d, unsigned int timeout_ms)
{
    unsigned int elapsed;
    unsigned int closed;
    unsigned int inta;
    int nvm = 0;
    int echo = 0;
    int alive = 0;
    int tx_ant = 0;
    int smem = 0;

    if (!g_rx.ready)
        return -1;

    klog("IWL: waiting for NVM_ACCESS response (timeout=%u ms)\n", timeout_ms);

    for (elapsed = 0; elapsed < timeout_ms; elapsed++) {
        dma_barrier();
        closed = ((const volatile struct iwl_rb_status *)g_rx.stts)->closed_rb_num;
        closed &= (g_rx.n - 1u);

        while (g_rx.read != closed) {
            const unsigned char *buf =
                (const unsigned char *)g_rx.bufs +
                (unsigned long long)g_rx.read * IWL_RX_BUF_SIZE;

            iwl_rx_handle_packet(d, buf, &alive, &echo, &nvm, &tx_ant, &smem);
            g_rx.read = (g_rx.read + 1u) & (g_rx.n - 1u);
            if (nvm)
                break;
        }
        if (nvm)
            break;

        inta = iwl_read32(d, IWL_CSR_INT);
        if ((inta & IWL_CSR_INT_BIT_HW_ERR) != 0) {
            klog("IWL: HW error while waiting NVM (CSR_INT=0x%08x)\n", inta);
            iwl_write32(d, IWL_CSR_INT, IWL_CSR_INT_BIT_HW_ERR);
        }
        if ((inta & IWL_CSR_INT_BIT_FH_RX) != 0) {
            iwl_write32(d, IWL_CSR_INT, IWL_CSR_INT_BIT_FH_RX);
            iwl_write32(d, IWL_CSR_FH_INT_STATUS, IWL_CSR_FH_INT_RX_MASK);
        }
        delay_ms(1);
    }

    if (nvm) {
        klog("IWL: NVM response received after %u ms\n", elapsed);
        return 0;
    }

    klog("IWL: NVM timeout after %u ms CSR_INT=0x%08x FH_INT=0x%08x "
         "closed=%u read=%u GP1=0x%08x GP2=0x%08x\n",
         timeout_ms, iwl_read32(d, IWL_CSR_INT),
         iwl_read32(d, IWL_CSR_FH_INT_STATUS),
         ((const volatile struct iwl_rb_status *)g_rx.stts)->closed_rb_num,
         g_rx.read, iwl_read32(d, IWL_CSR_UCODE_DRV_GP1),
         iwl_read32(d, IWL_CSR_UCODE_DRV_GP2));
    return -1;
}

int iwl_rx_wait_tx_ant(const struct iwl_dev *d, unsigned int timeout_ms)
{
    unsigned int elapsed;
    unsigned int closed;
    unsigned int inta;
    int tx_ant = 0;
    int echo = 0;
    int nvm = 0;
    int alive = 0;

    if (!g_rx.ready)
        return -1;

    int smem = 0;

    klog("IWL: waiting for TX_ANT response (timeout=%u ms)\n", timeout_ms);

    for (elapsed = 0; elapsed < timeout_ms; elapsed++) {
        dma_barrier();
        closed = ((const volatile struct iwl_rb_status *)g_rx.stts)->closed_rb_num;
        closed &= (g_rx.n - 1u);

        while (g_rx.read != closed) {
            const unsigned char *buf =
                (const unsigned char *)g_rx.bufs +
                (unsigned long long)g_rx.read * IWL_RX_BUF_SIZE;

            iwl_rx_handle_packet(d, buf, &alive, &echo, &nvm, &tx_ant, &smem);
            g_rx.read = (g_rx.read + 1u) & (g_rx.n - 1u);
            if (tx_ant)
                break;
        }
        if (tx_ant)
            break;

        inta = iwl_read32(d, IWL_CSR_INT);
        if ((inta & IWL_CSR_INT_BIT_HW_ERR) != 0) {
            klog("IWL: HW error while waiting TX_ANT (CSR_INT=0x%08x)\n", inta);
            iwl_write32(d, IWL_CSR_INT, IWL_CSR_INT_BIT_HW_ERR);
        }
        if ((inta & IWL_CSR_INT_BIT_FH_RX) != 0) {
            iwl_write32(d, IWL_CSR_INT, IWL_CSR_INT_BIT_FH_RX);
            iwl_write32(d, IWL_CSR_FH_INT_STATUS, IWL_CSR_FH_INT_RX_MASK);
        }
        delay_ms(1);
    }

    if (tx_ant) {
        klog("IWL: TX_ANT response received after %u ms\n", elapsed);
        return 0;
    }

    klog("IWL: TX_ANT timeout after %u ms CSR_INT=0x%08x FH_INT=0x%08x "
         "closed=%u read=%u GP1=0x%08x GP2=0x%08x\n",
         timeout_ms, iwl_read32(d, IWL_CSR_INT),
         iwl_read32(d, IWL_CSR_FH_INT_STATUS),
         ((const volatile struct iwl_rb_status *)g_rx.stts)->closed_rb_num,
         g_rx.read, iwl_read32(d, IWL_CSR_UCODE_DRV_GP1),
         iwl_read32(d, IWL_CSR_UCODE_DRV_GP2));
    return -1;
}

void iwl_rx_fini(const struct iwl_dev *d)
{
    if (!g_rx.ready)
        return;

    if (iwl_grab_nic_access((struct iwl_dev *)d) != 0) {
        /* Never free buffers while the device may still be writing. */
        klog("IWL: RFH stop skipped: NIC access unavailable\n");
        return;
    }
    iwl_rx_prph_write(d, IWL_RFH_RXF_DMA_CFG, 0);
    iwl_rx_prph_write(d, IWL_RFH_RXF_RXQ_ACTIVE, 0);
    iwl_release_nic_access((struct iwl_dev *)d);
    iwl_rx_free_ring();
    klog("IWL: RFH ring stopped and freed\n");
}


int iwl_rx_wait_smem(const struct iwl_dev *d, unsigned int timeout_ms)
{
    unsigned int elapsed;
    unsigned int closed;
    unsigned int inta;
    int smem = 0;
    int echo = 0;
    int nvm = 0;
    int alive = 0;
    int tx_ant = 0;

    if (!g_rx.ready)
        return -1;

    klog("IWL: waiting for SHARED_MEM response (timeout=%u ms)\n", timeout_ms);

    for (elapsed = 0; elapsed < timeout_ms; elapsed++) {
        dma_barrier();
        closed = ((const volatile struct iwl_rb_status *)g_rx.stts)->closed_rb_num;
        closed &= (g_rx.n - 1u);

        while (g_rx.read != closed) {
            const unsigned char *buf =
                (const unsigned char *)g_rx.bufs +
                (unsigned long long)g_rx.read * IWL_RX_BUF_SIZE;

            iwl_rx_handle_packet(d, buf, &alive, &echo, &nvm, &tx_ant, &smem);
            g_rx.read = (g_rx.read + 1u) & (g_rx.n - 1u);
            if (smem)
                break;
        }
        if (smem)
            break;

        inta = iwl_read32(d, IWL_CSR_INT);
        if ((inta & IWL_CSR_INT_BIT_HW_ERR) != 0) {
            klog("IWL: HW error while waiting SHARED_MEM (CSR_INT=0x%08x)\n", inta);
            iwl_write32(d, IWL_CSR_INT, IWL_CSR_INT_BIT_HW_ERR);
        }
        if ((inta & IWL_CSR_INT_BIT_FH_RX) != 0) {
            iwl_write32(d, IWL_CSR_INT, IWL_CSR_INT_BIT_FH_RX);
            iwl_write32(d, IWL_CSR_FH_INT_STATUS, IWL_CSR_FH_INT_RX_MASK);
        }
        delay_ms(1);
    }

    if (smem) {
        klog("IWL: SHARED_MEM response received after %u ms\n", elapsed);
        return 0;
    }

    klog("IWL: SHARED_MEM timeout after %u ms CSR_INT=0x%08x FH_INT=0x%08x "
         "closed=%u read=%u GP1=0x%08x GP2=0x%08x\n",
         timeout_ms, iwl_read32(d, IWL_CSR_INT),
         iwl_read32(d, IWL_CSR_FH_INT_STATUS),
         ((const volatile struct iwl_rb_status *)g_rx.stts)->closed_rb_num,
         g_rx.read, iwl_read32(d, IWL_CSR_UCODE_DRV_GP1),
         iwl_read32(d, IWL_CSR_UCODE_DRV_GP2));
    return -1;
}
