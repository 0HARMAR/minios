/*
 * iwl_tx.c - Qu gen2 host-command queue.
 *
 * Linux allocates the command queue with iwl_txq_gen2_init() and points
 * context-info.hcmd_cfg.cmd_queue_addr at txq->dma_addr.  For 22000 the TFD
 * is 256 bytes, so 32 command-queue entries are one 8 KiB contiguous block.
 * The context-info hcmd_cfg.cmd_queue_size is TFD_QUEUE_CB_SIZE(32) = 2.
 *
 *   struct iwl_tfh_tfd {
 *       __le16 num_tbs;
 *       struct iwl_tfh_tb { __le16 tb_len; __le64 addr; } tbs[25];
 *       __le32 __pad;
 *   } __packed;                       // 256 bytes
 *
 * Linux marks every unused TFD invalid by pointing its first TB at a tiny
 * dummy command.  We do the same; the firmware only reads the slot named by
 * the write pointer, but prefetching an all-zero TFD is not what Linux does.
 * The first host command sent here is TX_ANT_CONFIGURATION_CMD, which Linux
 * sends right after the Smart Fifo configuration.  ECHO_CMD and
 * NVM_ACCESS_CMD are kept as diagnostics but are not used.
 */
#include "iwl_tx.h"
#include "iwl_csr.h"
#include "dma.h"
#include "log.h"
#include "string.h"

#define IWL_TX_TFD_SIZE       256u
#define IWL_TX_TFD_ENTRIES    32u
#define IWL_TX_QUEUE_BYTES    (IWL_TX_TFD_SIZE * IWL_TX_TFD_ENTRIES)
#define IWL_TX_QUEUE_ALIGN    256u
#define IWL_TX_CMD_BYTES      16384u
#define IWL_TX_CMD_ALIGN      16u
#define IWL_TX_CMD_SLOT_BYTES 4096u
#define IWL_TX_CMD_SLOTS      4u
#define IWL_TX_FIRST_TB_SIZE  20u
#define IWL_TX_FIRST_TB_STRIDE 64u
#define IWL_TX_INVALID_BYTES  256u
#define IWL_TX_INVALID_ALIGN  256u
#define IWL_TX_FIRST_TB_BYTES (IWL_TX_FIRST_TB_STRIDE * IWL_TX_TFD_ENTRIES)
#define IWL_TX_FIRST_TB_ALIGN 64u
#define IWL_TX_CMD_QUEUE_ID   0u

/* Legacy group, ECHO_CMD. */
#define IWL_ECHO_CMD          0x03u

/* Linux sends this to select the valid TX antenna chains. */
#define IWL_TX_ANT_CONFIGURATION_CMD 0x98u

/* Linux uses this dummy command to mark unused TFDs. */
#define IWL_INVALID_WR_PTR_CMD 0x06u
#define IWL_DEBUG_GROUP        0x0Fu

struct iwl_tfh_tb {
    unsigned short tb_len;
    unsigned long long addr;
} __attribute__((packed));

struct iwl_tfh_tfd {
    unsigned short num_tbs;
    struct iwl_tfh_tb tbs[25];
    unsigned int pad;
} __attribute__((packed));

struct iwl_cmd_header_wide {
    unsigned char cmd;
    unsigned char group_id;
    unsigned short sequence;
    unsigned short length;
    unsigned char reserved;
    unsigned char version;
} __attribute__((packed));

struct iwl_tx_ring {
    void *tfds;
    void *cmd;
    void *invalid;
    void *first_tb;
    unsigned long long tfds_phys;
    unsigned long long cmd_phys;
    unsigned long long invalid_phys;
    unsigned long long first_tb_phys;
    unsigned int wptr;
    unsigned int slot;
    int ready;
};

static struct iwl_tx_ring g_tx;

static void iwl_tx_init_invalid_cmd(void)
{
    struct iwl_cmd_header_wide *bad;

    bad = (struct iwl_cmd_header_wide *)g_tx.invalid;
    memset(bad, 0, sizeof(*bad));
    bad->cmd = IWL_INVALID_WR_PTR_CMD;
    bad->group_id = IWL_DEBUG_GROUP;
    bad->sequence = 0xFFFFu;
    bad->length = 0;
    bad->reserved = 0;
    bad->version = 0;
}

/*
 * Linux marks every unused TFD invalid by pointing TB0 at a tiny dummy
 * command.  A zeroed TFD looks like num_tbs=0 to us, but the device may
 * prefetch the next slot before the host rings the doorbell; give it the
 * same shape Linux does.
 */
static void iwl_tx_init_invalid_tfds(void)
{
    unsigned int i;

    for (i = 0; i < IWL_TX_TFD_ENTRIES; i++) {
        struct iwl_tfh_tfd *tfd =
            (struct iwl_tfh_tfd *)((unsigned char *)g_tx.tfds +
                                   i * IWL_TX_TFD_SIZE);
        memset(tfd, 0, sizeof(*tfd));
        tfd->num_tbs = 1;
        tfd->tbs[0].tb_len = 8;
        tfd->tbs[0].addr = g_tx.invalid_phys;
    }
}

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

    g_tx.first_tb = dma_alloc(IWL_TX_FIRST_TB_BYTES, IWL_TX_FIRST_TB_ALIGN,
                              &g_tx.first_tb_phys);
    if (g_tx.first_tb == (void *)0) {
        klog("IWL: TX first-TB buffer allocation failed\n");
        dma_free(g_tx.tfds, IWL_TX_QUEUE_BYTES);
        memset(&g_tx, 0, sizeof(g_tx));
        return -1;
    }
    memset(g_tx.first_tb, 0, IWL_TX_FIRST_TB_BYTES);

    g_tx.cmd = dma_alloc(IWL_TX_CMD_BYTES, IWL_TX_CMD_ALIGN,
                         &g_tx.cmd_phys);
    if (g_tx.cmd == (void *)0) {
        klog("IWL: TX command buffer allocation failed\n");
        dma_free(g_tx.tfds, IWL_TX_QUEUE_BYTES);
        memset(&g_tx, 0, sizeof(g_tx));
        return -1;
    }
    memset(g_tx.cmd, 0, IWL_TX_CMD_BYTES);

    g_tx.invalid = dma_alloc(IWL_TX_INVALID_BYTES, IWL_TX_INVALID_ALIGN,
                             &g_tx.invalid_phys);
    if (g_tx.invalid == (void *)0) {
        klog("IWL: TX invalid-TFD buffer allocation failed\n");
        dma_free(g_tx.cmd, IWL_TX_CMD_BYTES);
        dma_free(g_tx.first_tb, IWL_TX_FIRST_TB_BYTES);
        dma_free(g_tx.tfds, IWL_TX_QUEUE_BYTES);
        memset(&g_tx, 0, sizeof(g_tx));
        return -1;
    }
    memset(g_tx.invalid, 0, IWL_TX_INVALID_BYTES);
    iwl_tx_init_invalid_cmd();
    iwl_tx_init_invalid_tfds();

    dma_barrier();
    g_tx.wptr = 0;
    g_tx.slot = 0;
    g_tx.ready = 1;

    klog("IWL: gen2 TX TFD queue ready phys=0x%08x entries=%u tfd=%u B\n",
         (unsigned int)g_tx.tfds_phys, IWL_TX_TFD_ENTRIES, IWL_TX_TFD_SIZE);
    klog("IWL: gen2 TX first-TB buffer phys=0x%08x size=%u B\n",
         (unsigned int)g_tx.first_tb_phys, IWL_TX_FIRST_TB_BYTES);
    klog("IWL: gen2 TX command buffer phys=0x%08x size=%u B\n",
         (unsigned int)g_tx.cmd_phys, IWL_TX_CMD_BYTES);
    klog("IWL: gen2 TX invalid TFD buffer phys=0x%08x size=8 B\n",
         (unsigned int)g_tx.invalid_phys);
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

struct iwl_nvm_access_cmd {
    unsigned char op_code;
    unsigned char target;
    unsigned short type;
    unsigned short offset;
    unsigned short length;
} __attribute__((packed));

struct iwl_tx_ant_cfg_cmd {
    unsigned int valid;
} __attribute__((packed));

#define IWL_SF_NUM_SCENARIO 5u
#define IWL_SF_NUM_TIMEOUT_TYPES 2u

struct iwl_sf_cfg_cmd {
    unsigned int state;
    unsigned int watermark[2];
    unsigned int long_delay_timeouts[IWL_SF_NUM_SCENARIO]
                                   [IWL_SF_NUM_TIMEOUT_TYPES];
    unsigned int full_on_timeouts[IWL_SF_NUM_SCENARIO]
                                 [IWL_SF_NUM_TIMEOUT_TYPES];
} __attribute__((packed));

#define IWL_REPLY_SF_CFG_CMD 0xD1u
#define IWL_SF_INIT_OFF 3u
#define IWL_SF_W_MARK_SCAN 4096u
#define IWL_SF_W_MARK_MIMO2 8192u
#define IWL_SF_LONG_DELAY_AGING_TIMER 1000000u
#define IWL_SF_AGING_TIMER_DEF 400u
#define IWL_SF_IDLE_TIMER_DEF 160u

#define IWL_NVM_READ_OPCODE    0u
#define IWL_NVM_TARGET_CACHE   0u
#define IWL_NVM_SECTION_SW     1u
#define IWL_NVM_READ_LENGTH    4u

/*
 * Queue one host command on command queue 0.  Linux keeps the command in
 * txq->entries[idx].cmd and copies its first 20 bytes to first_tb_bufs[idx];
 * TB0 points at that bi-directional buffer, TB1 at the remainder.
 */
static int iwl_tx_enqueue(const struct iwl_dev *d, unsigned char cmd,
                          unsigned char group, const void *payload,
                          unsigned int payload_len, const char *name)
{
    struct iwl_tfh_tfd *tfd;
    struct iwl_cmd_header_wide *hdr;
    unsigned int total = (unsigned int)sizeof(*hdr) + payload_len;
    unsigned int idx = g_tx.wptr & (IWL_TX_TFD_ENTRIES - 1u);
    unsigned int next = (idx + 1u) & (IWL_TX_TFD_ENTRIES - 1u);
    unsigned int slot = g_tx.slot;
    unsigned long long cmd_phys;
    unsigned long long first_tb_phys;
    unsigned int tb0 = total < IWL_TX_FIRST_TB_SIZE ? total : IWL_TX_FIRST_TB_SIZE;
    unsigned char *cmd_base;

    if (!g_tx.ready)
        return -1;
    if (slot >= IWL_TX_CMD_SLOTS) {
        klog("IWL: TX command slot invalid: %u\n", slot);
        return -1;
    }

    cmd_phys = g_tx.cmd_phys + (unsigned long long)slot * IWL_TX_CMD_SLOT_BYTES;
    first_tb_phys = g_tx.first_tb_phys +
                    (unsigned long long)idx * IWL_TX_FIRST_TB_STRIDE;
    if (cmd_phys > 0xFFFFFFFFull) {
        klog("IWL: TX command buffer above 4 GiB\n");
        return -1;
    }
    if (total > IWL_TX_CMD_SLOT_BYTES) {
        klog("IWL: TX command too large: %u bytes\n", total);
        return -1;
    }

    cmd_base = (unsigned char *)g_tx.cmd + slot * IWL_TX_CMD_SLOT_BYTES;
    memset(cmd_base, 0, IWL_TX_CMD_SLOT_BYTES);
    hdr = (struct iwl_cmd_header_wide *)cmd_base;
    hdr->cmd = cmd;
    hdr->group_id = group;
    hdr->sequence = (unsigned short)idx;  /* queue 0, TFD index */
    hdr->length = (unsigned short)payload_len;
    hdr->reserved = 0;
    hdr->version = 0;
    if (payload_len != 0 && payload != (const void *)0)
        memcpy(cmd_base + sizeof(*hdr), payload, payload_len);

    /* Linux copies the first 20 bytes into a separate bi-directional TB. */
    memcpy((unsigned char *)g_tx.first_tb +
               (unsigned long long)idx * IWL_TX_FIRST_TB_STRIDE,
           cmd_base, tb0);

    tfd = (struct iwl_tfh_tfd *)((unsigned char *)g_tx.tfds +
                                 idx * IWL_TX_TFD_SIZE);
    memset(tfd, 0, sizeof(*tfd));
    tfd->num_tbs = 1;
    tfd->tbs[0].tb_len = (unsigned short)tb0;
    tfd->tbs[0].addr = first_tb_phys;

    /* Linux splits host commands at the first 20 bytes. */
    if (total > tb0) {
        tfd->num_tbs = 2;
        tfd->tbs[1].tb_len = (unsigned short)(total - tb0);
        tfd->tbs[1].addr = cmd_phys + tb0;
    }

    dma_barrier();

    g_tx.wptr = next;
    g_tx.slot = (slot + 1u) % IWL_TX_CMD_SLOTS;

    iwl_write32(d, IWL_CSR_HBUS_TARG_WRPTR,
                (IWL_TX_CMD_QUEUE_ID << 16) | next);

    klog("IWL: TX %s queued cmd=0x%02x group=%u len=%u idx=%u tbs=%u "
         "tb0=0x%08x/%u wrptr=%u\n",
         name, cmd, group, total, idx, tfd->num_tbs,
         (unsigned int)first_tb_phys, tb0, next);
    {
        const unsigned char *q = (const unsigned char *)tfd;
        const unsigned char *f = (const unsigned char *)g_tx.first_tb +
                                 (unsigned long long)idx * IWL_TX_FIRST_TB_STRIDE;
        klog("IWL: TX raw tfd[0..7]=%02x %02x %02x %02x %02x %02x %02x %02x "
             "first=%02x %02x %02x %02x %02x %02x %02x %02x\n",
             q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7],
             f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]);
    }
    klog("IWL: TX doorbell readback HBUS_TARG_WRPTR=0x%08x\n",
         iwl_read32(d, IWL_CSR_HBUS_TARG_WRPTR));
    return 0;
}

int iwl_tx_send_echo(const struct iwl_dev *d)
{
    return iwl_tx_enqueue(d, IWL_ECHO_CMD, 0u, (const void *)0, 0u, "echo");
}

int iwl_tx_send_sf_cfg(const struct iwl_dev *d)
{
    struct iwl_sf_cfg_cmd cmd;
    unsigned int i, j;

    memset(&cmd, 0, sizeof(cmd));
    cmd.state = IWL_SF_INIT_OFF;
    cmd.watermark[0] = IWL_SF_W_MARK_SCAN;
    cmd.watermark[1] = IWL_SF_W_MARK_MIMO2;
    for (i = 0; i < IWL_SF_NUM_SCENARIO; i++) {
        for (j = 0; j < IWL_SF_NUM_TIMEOUT_TYPES; j++) {
            cmd.long_delay_timeouts[i][j] = IWL_SF_LONG_DELAY_AGING_TIMER;
            cmd.full_on_timeouts[i][j] =
                j == 0 ? IWL_SF_AGING_TIMER_DEF : IWL_SF_IDLE_TIMER_DEF;
        }
    }

    klog("IWL: SF_CFG state=%u watermark=%u/%u\n",
         cmd.state, cmd.watermark[0], cmd.watermark[1]);
    return iwl_tx_enqueue(d, IWL_REPLY_SF_CFG_CMD, 0u, &cmd, sizeof(cmd),
                          "sf-cfg");
}

int iwl_tx_send_smem_cfg(const struct iwl_dev *d)
{
    return iwl_tx_enqueue(d, 0x00u, 0x00u, (const void *)0, 0u, "smem-cfg");
}

int iwl_tx_send_tx_ant(const struct iwl_dev *d, unsigned int valid_ant)
{
    struct iwl_tx_ant_cfg_cmd cmd;

    cmd.valid = valid_ant;
    klog("IWL: TX_ANT_CONFIGURATION_CMD valid=0x%08x\n", valid_ant);
    return iwl_tx_enqueue(d, IWL_TX_ANT_CONFIGURATION_CMD, 0u, &cmd,
                          sizeof(cmd), "tx-ant");
}

int iwl_tx_send_nvm_read(const struct iwl_dev *d)
{
    struct iwl_nvm_access_cmd cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.op_code = IWL_NVM_READ_OPCODE;
    cmd.target = IWL_NVM_TARGET_CACHE;
    cmd.type = IWL_NVM_SECTION_SW;
    cmd.offset = 0;
    cmd.length = IWL_NVM_READ_LENGTH;

    klog("IWL: NVM read request type=%u target=%u offset=%u len=%u\n",
         cmd.type, cmd.target, cmd.offset, cmd.length);
    return iwl_tx_enqueue(d, IWL_NVM_ACCESS_CMD, 0u, &cmd, sizeof(cmd),
                          "nvm-read");
}
