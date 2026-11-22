/*
 * iwl_tx.c - Qu gen2 host-command queue.
 *
 * Linux allocates the command queue with iwl_txq_gen2_init() and points
 * context-info.hcmd_cfg.cmd_queue_addr at txq->dma_addr.  For 22000 the TFD
 * is 256 bytes, so 256 entries are one 64 KiB contiguous DMA block:
 *
 *   struct iwl_tfh_tfd {
 *       __le16 num_tbs;
 *       struct iwl_tfh_tb { __le16 tb_len; __le64 addr; } tbs[25];
 *       __le32 __pad;
 *   } __packed;                       // 256 bytes
 *
 * The queue is zeroed before the context-info kick.  The firmware does not
 * read it until the host rings HBUS_TARG_WRPTR, so an empty queue is valid.
 * Host commands are deliberately not sent yet; this file first makes the
 * queue real instead of a 32 KiB placeholder.
 */
#include "iwl_tx.h"
#include "dma.h"
#include "log.h"
#include "string.h"

#define IWL_TX_TFD_SIZE       256u
#define IWL_TX_TFD_ENTRIES    256u
#define IWL_TX_QUEUE_BYTES    (IWL_TX_TFD_SIZE * IWL_TX_TFD_ENTRIES)
#define IWL_TX_QUEUE_ALIGN    256u

struct iwl_tfh_tb {
    unsigned short tb_len;
    unsigned long long addr;
} __attribute__((packed));

struct iwl_tfh_tfd {
    unsigned short num_tbs;
    struct iwl_tfh_tb tbs[25];
    unsigned int pad;
} __attribute__((packed));

struct iwl_tx_ring {
    void *tfds;
    unsigned long long tfds_phys;
    int ready;
};

static struct iwl_tx_ring g_tx;

int iwl_tx_prepare(const struct iwl_dev *d)
{
    (void)d;

    if (g_tx.ready)
        return 0;

    if (sizeof(struct iwl_tfh_tfd) != IWL_TX_TFD_SIZE) {
        klog("IWL: TX TFD size %u, expected %u\n",
             (unsigned int)sizeof(struct iwl_tfh_tfd), IWL_TX_TFD_SIZE);
        return -1;
    }

    g_tx.tfds = dma_alloc(IWL_TX_QUEUE_BYTES, IWL_TX_QUEUE_ALIGN,
                          &g_tx.tfds_phys);
    if (g_tx.tfds == (void *)0) {
        klog("IWL: TX TFD queue allocation failed (%u bytes)\n",
             IWL_TX_QUEUE_BYTES);
        return -1;
    }

    memset(g_tx.tfds, 0, IWL_TX_QUEUE_BYTES);
    dma_barrier();
    g_tx.ready = 1;

    klog("IWL: gen2 TX TFD queue ready phys=0x%08x entries=%u tfd=%u B\n",
         (unsigned int)g_tx.tfds_phys, IWL_TX_TFD_ENTRIES, IWL_TX_TFD_SIZE);
    return 0;
}

int iwl_tx_dma(const struct iwl_dev *d, unsigned long long *tfd_phys)
{
    (void)d;
    if (!g_tx.ready || tfd_phys == (unsigned long long *)0)
        return -1;
    *tfd_phys = g_tx.tfds_phys;
    return 0;
}
