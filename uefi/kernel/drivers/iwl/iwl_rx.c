// SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
// Portions derived from Linux drivers/net/wireless/intel/iwlwifi
// (Copyright (C) Intel Corporation), used under BSD-3-Clause.

/*
 * iwl_rx.c - gen2 (MQ) receive ring, notification dispatch and restock.
 *
 * Layout and restock rules follow Linux pcie/gen1_2/rx.c:
 *   _iwl_pcie_rx_init(), iwl_pcie_gen2_rx_init(),
 *   iwl_pcie_restock_bd(), iwl_pcie_rxmq_restock(), iwl_pcie_rx_handle_rb().
 * For 22000 < AX210 the free RBD is __le64 (address | 12-bit VID) and the
 * used-BD ring is an array of __le32 with the 12-bit VID in bits 11:0.
 */
#include "iwl_drv.h"
#include "log.h"
#include "string.h"
#include "delay.h"

#include "iwl_csr.h"
#include "iwl_fh.h"
#include "iwl_prph.h"
#include "cmdhdr.h"
#include "commands.h"
#include "alive.h"

#define FH_RSCSR_FRAME_SIZE_MSK 0x00003FFFU
#define IWL_RX_QMASK (IWL_RX_QUEUE_SIZE - 1)

int iwl_rx_alloc(void)
{
    u32 i;

    /*
     * iwl_pcie_gen2_rx_init(): set the interrupt coalescing timer, then
     * allocate the queues.  The RFH itself is configured by the firmware.
     */
    *(volatile u8 *)(iwl.mmio + CSR_INT_COALESCING) = IWL_HOST_INT_TIMEOUT_DEF;

    iwl.rx.bd = dma_alloc(IWL_RX_QUEUE_SIZE * sizeof(__le64), 4096,
                          &iwl.rx.bd_dma);
    iwl.rx.used_bd = dma_alloc(IWL_RX_QUEUE_SIZE * sizeof(__le32), 4096,
                               &iwl.rx.used_bd_dma);
    iwl.rx.rb_stts = dma_alloc(4096, 4096, &iwl.rx.rb_stts_dma);

    if (!iwl.rx.bd || !iwl.rx.used_bd || !iwl.rx.rb_stts) {
        klog("IWL: RX ring DMA alloc failed\n");
        return -1;
    }

    memset(iwl.rx.bd, 0, IWL_RX_QUEUE_SIZE * sizeof(__le64));
    memset(iwl.rx.used_bd, 0, IWL_RX_QUEUE_SIZE * sizeof(__le32));
    memset(iwl.rx.rb_stts, 0, 4096);

    for (i = 0; i < IWL_RX_NUM_BUFS; i++) {
        u64 dma;

        iwl.rx.buf[i] = dma_alloc(IWL_RX_BUF_SIZE, 4096, &dma);
        if (!iwl.rx.buf[i]) {
            klog("IWL: RX buffer %u alloc failed\n", i);
            return -1;
        }
        iwl.rx.buf_dma[i] = dma;
        ((__le64 *)iwl.rx.bd)[i] = cpu_to_le64(dma | (u64)(i + 1));
    }

    iwl.rx.write = IWL_RX_NUM_BUFS;
    iwl.rx.read = 0;
    iwl.rx.write_actual = iwl.rx.write & ~7U;
    iwl.rx.closed = 0;

    klog("IWL: RX ring bd@0x%llx used@0x%llx stts@0x%llx, %u bufs\n",
         iwl.rx.bd_dma, iwl.rx.used_bd_dma, iwl.rx.rb_stts_dma,
         IWL_RX_NUM_BUFS);

    return 0;
}

/*
 * iwl_pcie_rxmq_restock(): the RBD entries are already populated; publish
 * the write index in multiples of 8, exactly like iwl_pcie_rxq_inc_wr_ptr().
 */
int iwl_rx_restock(void)
{
    iwl_write32(RFH_Q0_FRBDCB_WIDX_TRG, iwl.rx.write_actual);
    mmio_barrier();
    return 0;
}

static u32 rx_closed_count(void)
{
    struct iwl_rb_status *st = (struct iwl_rb_status *)iwl.rx.rb_stts;

    return le16_to_cpu(st->closed_rb_num) & 0xFFFU;
}

/*
 * Return a consumed RBD to the ring.  This mirrors what
 * iwl_pcie_rx_handle_rb() + iwl_pcie_rxq_restock()/inc_wr_ptr() do with a
 * single buffer: re-point the next free entry, bump write, publish WIDX.
 */
static void rx_reclaim(u32 idx)
{
    u32 vid = le32_to_cpu(((__le32 *)iwl.rx.used_bd)[idx]) & 0xFFFU;

    if (vid != 0 && vid <= IWL_RX_NUM_BUFS) {
        ((__le64 *)iwl.rx.bd)[iwl.rx.write] =
            cpu_to_le64(iwl.rx.buf_dma[vid - 1] | (u64)vid);
        iwl.rx.write = (iwl.rx.write + 1) & IWL_RX_QMASK;

        if (iwl.rx.write_actual != (iwl.rx.write & ~7U)) {
            iwl.rx.write_actual = iwl.rx.write & ~7U;
            iwl_write32(RFH_Q0_FRBDCB_WIDX_TRG, iwl.rx.write_actual);
        }
    }

    ((__le32 *)iwl.rx.used_bd)[idx] = 0;
    iwl.rx.read = (idx + 1) & IWL_RX_QMASK;
}

/*
 * iwl_pcie_rx_handle_rb(): consume one closed RBD and copy the packet.
 * Returns 1 on a packet, 0 if nothing is pending, -1 for a bad entry.
 */
int iwl_rx_poll_msg(struct iwl_rx_msg *msg)
{
    u32 closed = rx_closed_count();
    u32 idx;
    u32 vid;
    u32 len_n_flags;
    u32 len;
    u32 copy;
    const u8 *pkt;
    const struct iwl_cmd_header *hdr;

    if (!msg)
        return -1;

    if (closed == iwl.rx.read)
        return 0;

    idx = iwl.rx.read;
    vid = le32_to_cpu(((__le32 *)iwl.rx.used_bd)[idx]) & 0xFFFU;
    if (vid == 0 || vid > IWL_RX_NUM_BUFS) {
        klog("IWL: bad RX VID %u at index %u\n", vid, idx);
        rx_reclaim(idx);
        return -1;
    }

    pkt = iwl.rx.buf[vid - 1];
    len_n_flags = *(const u32 *)pkt;
    len = len_n_flags & FH_RSCSR_FRAME_SIZE_MSK;

    /*
     * len includes the 4-byte command header, so a header-only response
     * (payload length 0) has len == 4 and is valid.
     */
    if (len < sizeof(struct iwl_cmd_header) || len > IWL_RX_BUF_SIZE) {
        klog("IWL: bad RX length %u (len_n_flags=0x%08x)\n",
             len, len_n_flags);
        rx_reclaim(idx);
        return -1;
    }

    hdr = (const struct iwl_cmd_header *)(pkt + 4);
    msg->cmd = hdr->cmd;
    msg->group = hdr->group_id;
    msg->seq = le16_to_cpu(hdr->sequence);
    msg->len = (u16)(len - 4);
    copy = msg->len;
    if (copy > sizeof(msg->data))
        copy = sizeof(msg->data);
    memcpy(msg->data, pkt + 4 + sizeof(*hdr), copy);

    rx_reclaim(idx);
    return 1;
}

int iwl_rx_wait_alive(u32 timeout_ms)
{
    u32 ms;
    u32 inta = 0;

    for (ms = 0; ms < timeout_ms; ms++) {
        inta = iwl_read32(CSR_INT);
        if (inta & CSR_INT_BIT_ALIVE)
            break;
        if (inta & CSR_INT_BIT_SW_ERR) {
            klog("IWL: SW_ERR before ALIVE, CSR_INT=0x%08x\n", inta);
            return -1;
        }
        delay_ms(1);
    }

    if (!(inta & CSR_INT_BIT_ALIVE)) {
        klog("IWL: ALIVE timeout, CSR_INT=0x%08x GP_CNTRL=0x%08x "
             "GP1=0x%08x RESET=0x%08x HW_IF=0x%08x\n",
             iwl_read32(CSR_INT), iwl_read32(CSR_GP_CNTRL),
             iwl_read32(CSR_UCODE_DRV_GP1), iwl_read32(CSR_RESET),
             iwl_read32(CSR_HW_IF_CONFIG_REG));
        return -2;
    }

    klog("IWL: ALIVE interrupt cause=0x%08x after %u ms\n", inta, ms);
    iwl_write32(CSR_INT, inta & (CSR_INT_BIT_ALIVE | CSR_INT_BIT_FH_RX));

    iwl_rx_restock();
    klog("IWL: RFH restock wptr=%u\n", iwl.rx.write_actual);

    for (ms = 0; ms < 500; ms++) {
        struct iwl_rx_msg msg;
        int r = iwl_rx_poll_msg(&msg);

        if (r > 0) {
            if (msg.cmd == UCODE_ALIVE_NTFY && msg.group == 0) {
                const u8 *alive = msg.data;
                u16 status = (u16)(alive[0] | (alive[1] << 8));
                u32 major = (u32)(alive[4] | (alive[5] << 8) |
                                  (alive[6] << 16) |
                                  ((u32)alive[7] << 24));
                u32 minor = (u32)(alive[8] | (alive[9] << 8) |
                                  (alive[10] << 16) |
                                  ((u32)alive[11] << 24));

                klog("IWL: Rx alive len=%u seq=0x%04x\n",
                     msg.len, msg.seq);
                klog("IWL: ALIVE status=0x%04x lmac=%u.%u type=%u "
                     "subtype=%u\n",
                     status, major, minor, alive[13], alive[12]);
                return status == IWL_ALIVE_STATUS_OK ? 0 : -3;
            }
            klog("IWL: unexpected msg cmd=0x%02x group=%u len=%u\n",
                 msg.cmd, msg.group, msg.len);
        } else if (r == 0) {
            delay_ms(1);
        }
    }

    klog("IWL: ALIVE packet did not appear in the RX ring\n");
    return -4;
}
