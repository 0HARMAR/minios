// SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
// Portions derived from Linux drivers/net/wireless/intel/iwlwifi
// (Copyright (C) Intel Corporation), used under BSD-3-Clause.

/*
 * iwl_cmd.c - host command submission and synchronous response handling.
 *
 * Port of Linux iwl_trans_send_cmd()/iwl_trans_pcie_send_hcmd_sync()/
 * iwl_pcie_gen2_enqueue_hcmd() (pcie/gen1_2/tx-gen2.c:1197,
 * pcie/gen1_2/tx.c:2553) and the response side of iwl_pcie_hcmd_complete().
 *
 * The command queue is IBSS-free: one synchronous command at a time, no
 * stuck timer, no skb reclaim.  The wire format is byte-identical:
 *   - wide header (8 bytes), sequence = QUEUE_TO_SEQ(0) | INDEX_TO_SEQ(idx)
 *   - TB0 = 20-byte first-TB scratch buffer (iwl_pcie_first_tb_buf)
 *   - TB1 = remainder of host command
 *   - doorbell HBUS_TARG_WRPTR = next write index
 */
#include "iwl_drv.h"
#include "log.h"
#include "string.h"
#include "delay.h"

#include "iwl_csr.h"
#include "iwl_fh.h"
#include "cmdhdr.h"
#include "commands.h"
#include "system.h"

#define IWL_CMD_BUF_SIZE     4096
#define IWL_FIRST_TB_SIZE    20
#define IWL_FIRST_TB_ALIGN   64
#define IWL_CMD_TIMEOUT_MS   2000
#define IWL_QUEUE_MASK       (IWL_CMD_QUEUE_SIZE - 1)

static unsigned int cmd_seq(u32 idx)
{
    return QUEUE_TO_SEQ(0) | INDEX_TO_SEQ(idx);
}

static void cmd_handle_async(struct iwl_rx_msg *msg)
{
    /*
     * INIT_COMPLETE_NOTIF lives in enum iwl_legacy_cmds and is sent in
     * group 0 (LEGACY_GROUP); Linux matches it via the notification-wait
     * rule (rec_id == cmds[i], or DEF_ID(grp) for group 1).
     */
    if (msg->cmd == INIT_COMPLETE_NOTIF &&
        (msg->group == LEGACY_GROUP || msg->group == LONG_GROUP)) {
        iwl.init_complete = true;
        klog("IWL: INIT_COMPLETE_NOTIF\n");
        return;
    }

    klog("IWL: async msg cmd=0x%02x group=0x%02x seq=0x%04x len=%u\n",
         msg->cmd, msg->group, msg->seq, msg->len);
}

/*
 * iwl_trans_pcie_gen2_start_fw() + iwl_mvm_send_cmd(): submit one command
 * and wait for the matching response.  Returns 0 on success.
 */
int iwl_cmd_send_sync(u32 id, const void *payload, u16 len,
                      void *resp, u16 resp_max, u16 *resp_len)
{
    u32 idx = iwl.tx.write & IWL_QUEUE_MASK;
    u8 *buf = iwl.tx.cmd_bufs + idx * IWL_CMD_BUF_SIZE;
    struct iwl_cmd_header_wide *hdr = (struct iwl_cmd_header_wide *)buf;
    struct iwl_tfh_tfd *tfd;
    u16 copy_size = (u16)(sizeof(*hdr) + len);
    u16 tb0_size;
    u16 seq;
    u32 i;

    if (copy_size > IWL_CMD_BUF_SIZE) {
        klog("IWL: command 0x%x too large (%u)\n", id, copy_size);
        return -1;
    }

    if (resp_len)
        *resp_len = 0;

    memset(buf, 0, IWL_CMD_BUF_SIZE);
    hdr->cmd = iwl_cmd_opcode(id);
    hdr->group_id = iwl_cmd_groupid(id);
    hdr->version = iwl_cmd_version(id);
    hdr->sequence = cpu_to_le16((u16)cmd_seq(idx));
    hdr->length = cpu_to_le16(len);
    if (len != 0 && payload != (const void *)0)
        memcpy(buf + sizeof(*hdr), payload, len);

    seq = (u16)cmd_seq(idx);

    tb0_size = copy_size < IWL_FIRST_TB_SIZE ? copy_size : IWL_FIRST_TB_SIZE;
    memcpy(iwl.tx.first_tb + idx * IWL_FIRST_TB_ALIGN, buf, tb0_size);

    tfd = (struct iwl_tfh_tfd *)(iwl.tx.tfds + idx * IWL_TFD_SIZE);
    memset(tfd, 0, IWL_TFD_SIZE);
    tfd->num_tbs = 0;
    tfd->tbs[0].tb_len = cpu_to_le16(tb0_size);
    tfd->tbs[0].addr = cpu_to_le64(iwl.tx.first_tb_dma +
                                   idx * IWL_FIRST_TB_ALIGN);
    tfd->num_tbs = cpu_to_le16(1);

    if (copy_size > tb0_size) {
        tfd->tbs[1].tb_len = cpu_to_le16((u16)(copy_size - tb0_size));
        tfd->tbs[1].addr = cpu_to_le64(iwl.tx.cmd_bufs_dma +
                                       idx * IWL_CMD_BUF_SIZE + tb0_size);
        tfd->num_tbs = cpu_to_le16(2);
    }

    mmio_barrier();

    /* iwl_txq_inc_wr_ptr(): doorbell carries the *next* write index. */
    iwl.tx.write = (idx + 1) & IWL_QUEUE_MASK;
    iwl_write32(HBUS_TARG_WRPTR, iwl.tx.write | (0U << 16));

    for (i = 0; i < IWL_CMD_TIMEOUT_MS; i++) {
        struct iwl_rx_msg msg;
        int r = iwl_rx_poll_msg(&msg);

        if (r > 0) {
            if (((msg.seq >> 8) & 0x1fU) == 0 &&
                (msg.seq & 0xffU) == idx) {
                u16 copy = msg.len;

                if (resp_len)
                    *resp_len = copy;
                if (resp != (void *)0 && resp_max != 0) {
                    if (copy > resp_max)
                        copy = resp_max;
                    memcpy(resp, msg.data, copy);
                }
                iwl.tx.read = (idx + 1) & IWL_QUEUE_MASK;
                return 0;
            }
            cmd_handle_async(&msg);
            continue;
        }

        if (r == 0)
            delay_ms(1);
    }

    klog("IWL: command 0x%04x timeout (idx=%u seq=0x%04x)\n",
         id, idx, seq);
    klog("IWL:   CSR_INT=0x%08x GP1=0x%08x closed=%u read=%u write=%u\n",
         iwl_read32(CSR_INT), iwl_read32(CSR_UCODE_DRV_GP1),
         le16_to_cpu(((struct iwl_rb_status *)iwl.rx.rb_stts)->closed_rb_num)
             & 0xFFF,
         iwl.rx.read, iwl.rx.write);
    return -1;
}

/*
 * iwl_wait_init_complete(): the notification is asynchronous and may have
 * been consumed already while waiting for a command response.
 */
int iwl_cmd_wait_init_complete(u32 timeout_ms)
{
    u32 i;

    if (iwl.init_complete)
        return 0;

    for (i = 0; i < timeout_ms; i++) {
        struct iwl_rx_msg msg;
        int r = iwl_rx_poll_msg(&msg);

        if (r > 0) {
            cmd_handle_async(&msg);
            if (iwl.init_complete)
                return 0;
            continue;
        }
        if (r == 0)
            delay_ms(1);
    }

    klog("IWL: INIT_COMPLETE timeout\n");
    return -1;
}
