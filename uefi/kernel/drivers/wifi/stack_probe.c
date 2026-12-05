/*
 * PCI probe + firmware start for the vendored Linux iwlwifi stack.
 *
 * The probe is the *vendor* implementation (iwl_pci_gen1_2_probe).  We only
 * provide what Linux provides around it: a struct pci_dev, a mapped BAR0 and
 * the firmware-callback plumbing.
 *
 * Hand-rolling the probe here was a mistake: the previous version called
 * iwl_trans_pcie_start_hw() before the transport had an op_mode (Linux only
 * starts it from iwl_mvm_start_get_nvm()), and it skipped
 * iwl_trans_pcie_check_product_reset_status(), the CSR_HW_RF_ID read +
 * map_crf_id(), the iwl_pci_find_dev_info() RF-config lookup and the second
 * iwl_trans_set_info().
 */
#include <linux/types.h>
#include <linux/pci.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/string.h>

#include "iwl-trans.h"
#include "iwl-config.h"
#include "iwl-drv.h"
#include "iwl-csr.h"
#include "iwl-scd.h"
#include "iwl-io.h"
#include "pcie/gen1_2/internal.h"
#include "mvm/mvm.h"
#include "fw/api/datapath.h"
#include "fw/api/txq.h"
#include "fw/api/scan.h"

extern int pci_find_9560_bdf(unsigned int *bus, unsigned int *dev,
                             unsigned int *func);
extern int pci_lookup_9560(unsigned long long *bar0,
                           unsigned long long *size, int *is64);
extern int mmio_map(unsigned long long phys, unsigned long long size,
                    volatile void **virt);
extern void klog(const char *fmt, ...);
/* Progress label for the silent-spin failsafe in stack_platform.c. */
extern void minios_wifi_mark(const char *what);
extern void minios_set_trans_from_msix_entry(struct msix_entry *e);

/* BAR0 of the 9560, published for the MSI-X table programming in the
 * platform layer (the MSI-X table/PBA live inside BAR0). */
volatile void *wifi_bar0;
extern void minios_log_flush(void);

/* module_init() of the stack, in Linux link order. */
extern int cfg80211_init(void);
extern int ieee80211_init(void);
extern int iwl_drv_init(void);
extern int iwl_mvm_init(void);

/* Set once iwl_mvm_init() has registered the op mode (upstream keeps the
 * init functions static and uses module_init(), which this environment does
 * not run - the objects are globalized after compilation instead). */
int wifi_mvm_started;
extern int wifi_scan_realme(void);
extern struct iwl_trans *wifi_trans;

/*
 * Upstream's iwl_dev_info_table has no entry for 8086:34f0 / sub 0234 (that
 * entry only exists in distro kernels), so iwl_pci_find_dev_info() returns
 * NULL and iwl_pci_gen1_2_probe() fails with -EINVAL.  Supply the lookup
 * result from here; the driver object's own copy is weakened with objcopy so
 * this definition wins.  No upstream source is modified.
 */
/* iwl-config.h only declares the RF configs for some build configs. */
extern const struct iwl_rf_cfg iwl_rf_jf;

static const struct iwl_dev_info minios_9560_cnvi = {
	.cfg = &iwl_rf_jf,
	.name = "Intel(R) Dual Band Wireless-AC 9560",
	.device = 0x34f0,
};

const struct iwl_dev_info *
iwl_pci_find_dev_info(u16 device, u16 subsystem_device, u16 rf_type, u8 cdb,
		      u8 rf_id, u8 bw_limit, bool discrete)
{
	(void)device; (void)subsystem_device; (void)rf_type; (void)cdb;
	(void)rf_id; (void)bw_limit; (void)discrete;
	return &minios_9560_cnvi;
}

/*
 * The firmware build on this CNVi does not answer the legacy-id
 * MCC_UPDATE_CMD that cfg80211's regulatory hint sends during/right after a
 * scan: it times out, asserts, and the following connect requests then fail
 * with -EIO.  Upstream sends the command unconditionally; the old vendored
 * tree skipped only the post-scan regulatory one.  Reproduce that in the glue
 * by interposing on the symbol: mvm/nvm.o is renamed to
 * iwl_mvm_update_mcc_real by build.sh (objcopy, upstream source untouched)
 * and every caller lands here.  The pre-scan MCC (minios_scan_done == 0) still
 * goes to the real implementation.
 *
 * Note: the regulatory hint that fires while a scan is running is the world
 * domain ("ZZ"), so gating the skip on "alpha2 != ZZ" (as an earlier revision
 * did) let exactly the crashing command through.  Once a scan has been
 * started, skip *all* MCC updates regardless of alpha2.
 */
extern int minios_scan_done;
extern struct iwl_mcc_update_resp_v8 *
iwl_mvm_update_mcc_real(struct iwl_mvm *mvm, const char *alpha2,
			enum iwl_mcc_source src_id);

struct iwl_mcc_update_resp_v8 *
iwl_mvm_update_mcc(struct iwl_mvm *mvm, const char *alpha2,
		   enum iwl_mcc_source src_id)
{
	if (minios_scan_done) {
		klog("MCC: skip post-scan update alpha2=%c%c src=%d\n",
		     alpha2[0], alpha2[1], (int)src_id);
		return ERR_PTR(-EOPNOTSUPP);
	}
	return iwl_mvm_update_mcc_real(mvm, alpha2, src_id);
}

/*
 * This firmware build does not answer the synchronous SESSION_PROTECTION_CMD
 * that mac80211 sends for the auth exchange.  The command stays the active
 * synchronous one, so every following command (SESSION_PROTECTION retry,
 * MAC_CONFIG, PHY_CONTEXT, ...) fails with "a command is already active" and
 * the auth response is never received.  The old vendored tree disabled the
 * mechanism; interpose on the real worker in time-event.o and do the same.
 * Sources untouched; build.sh renames the symbol with objcopy.
 */
extern void iwl_mvm_schedule_session_protection_real(
	struct iwl_mvm *mvm, struct ieee80211_vif *vif,
	u32 duration, u32 min_duration, bool wait_for_notif,
	unsigned int link_id);

void iwl_mvm_schedule_session_protection(struct iwl_mvm *mvm,
					 struct ieee80211_vif *vif,
					 u32 duration, u32 min_duration,
					 bool wait_for_notif,
					 unsigned int link_id)
{
	(void)mvm; (void)vif; (void)min_duration; (void)wait_for_notif;
	klog("MVM: skip session protection duration=%u link=%u\n",
	     duration, link_id);
}

/*
 * Scan-complete diagnostics + safety net.  This firmware's SCAN_COMPLETE_UMAC
 * notification can race the scan-start bookkeeping (or carry a uid whose slot
 * does not match what iwl_mvm reg scan start recorded); when that happens
 * upstream's WARN_ON(!(scan_uid_status[uid] & scan_status)) fires and returns
 * early, so cfg80211 is never told the scan finished and rdev->scan_req never
 * clears -- the glue then times out.  Interpose the RX handler (objcopy rename
 * in build.sh; the upstream source stays untouched): log the real uid/status,
 * and if a regular scan is known to be active but this uid's slot was not
 * tagged, tag it so the upstream handler completes the scan instead of
 * bailing out.
 */
extern void iwl_mvm_rx_umac_scan_complete_notif_real(
	struct iwl_mvm *mvm, struct iwl_rx_cmd_buffer *rxb);

void iwl_mvm_rx_umac_scan_complete_notif(struct iwl_mvm *mvm,
					 struct iwl_rx_cmd_buffer *rxb)
{
	struct iwl_rx_packet *pkt = rxb_addr(rxb);
	struct iwl_umac_scan_complete *notif = (void *)pkt->data;
	u32 uid = (u32)notif->uid;

	if (uid < mvm->max_scans) {
		klog("SCANCOMPL: uid=%u uidst=0x%x scan_status=0x%x nstat=%u ebs=%u\n",
		     uid, (unsigned)mvm->scan_uid_status[uid],
		     (unsigned)mvm->scan_status, notif->status,
		     notif->ebs_status);
		if (!(mvm->scan_uid_status[uid] & mvm->scan_status) &&
		    (mvm->scan_status & IWL_MVM_SCAN_REGULAR_MASK)) {
			klog("SCANCOMPL: repair uid=%u -> REGULAR\n", uid);
			mvm->scan_uid_status[uid] = IWL_MVM_SCAN_REGULAR;
		}
	} else {
		klog("SCANCOMPL: uid=%u OUT-OF-RANGE max=%u scan_status=0x%x\n",
		     uid, (unsigned)mvm->max_scans,
		     (unsigned)mvm->scan_status);
	}

	iwl_mvm_rx_umac_scan_complete_notif_real(mvm, rxb);
}

/*
 * TX bring-up trace.  The auth frame is the first data-path frame, so this
 * shows whether mac80211/iwlmvm actually enqueue it, on which queue, and
 * whether the firmware advances the queue read pointer afterwards.  Only the
 * first frames are logged to keep the persistent log small.
 */
extern int iwl_txq_gen2_tx_real(struct iwl_trans *trans, struct sk_buff *skb,
				struct iwl_device_tx_cmd *dev_cmd, int txq_id);

int iwl_txq_gen2_tx(struct iwl_trans *trans, struct sk_buff *skb,
		    struct iwl_device_tx_cmd *dev_cmd, int txq_id)
{
	static int traces;
	struct iwl_trans_pcie *trans_pcie = IWL_TRANS_GET_PCIE_TRANS(trans);
	struct iwl_txq *txq = (txq_id >= 0 && txq_id < IWL_MAX_TVQM_QUEUES) ?
			      trans_pcie->txqs.txq[txq_id] : (struct iwl_txq *)0;
	u16 fc = 0;
	int ret;

	if (skb && skb->len >= 2)
		fc = (u16)(skb->data[0] | (skb->data[1] << 8));
	if (traces < 24) {
		klog("TX: q=%d len=%u fc=0x%04x\n", txq_id,
		     skb ? (unsigned)skb->len : 0, fc);
		traces++;
	}
	ret = iwl_txq_gen2_tx_real(trans, skb, dev_cmd, txq_id);
	if (txq && traces < 24) {
		u32 mask = trans->mac_cfg->base->max_tfd_queue_size - 1;
		u32 hw_rd = iwl_read_prph(trans, SCD_QUEUE_RDPTR(txq_id)) & mask;
		u32 hw_wr = iwl_read_prph(trans, SCD_QUEUE_WRPTR(txq_id)) & mask;
		u32 st = iwl_read_prph(trans, SCD_QUEUE_STATUS_BITS(txq_id));

		klog("TX: q=%d ret=%d wr=%d rd=%d\n", txq_id, ret,
		     txq->write_ptr, txq->read_ptr);
		klog("SCD: q=%d hw_rd=%u hw_wr=%u st=0x%x\n",
		     txq_id, hw_rd, hw_wr, st);
	}
	return ret;
}

void wifi_dump_txq(void)
{
	struct iwl_trans_pcie *trans_pcie;
	int i;

	if (!wifi_trans)
		return;
	trans_pcie = IWL_TRANS_GET_PCIE_TRANS(wifi_trans);
	for (i = 0; i < 16; i++) {
		struct iwl_txq *txq = trans_pcie->txqs.txq[i];

		if (!txq)
			continue;
		klog("TXQ%d: used=%d wr=%d rd=%d nwin=%d dma=0x%llx\n",
		     i, test_bit(i, trans_pcie->txqs.queue_used) ? 1 : 0,
		     txq->write_ptr, txq->read_ptr, txq->n_window,
		     (unsigned long long)txq->dma_addr);
	}
}

/*
 * The gen2 doorbell must not be written while the MAC clock is gated: the
 * write is silently dropped and the firmware never sees the new TFD.  The old
 * vendored tree patched iwl_txq_inc_wr_ptr() to wrap the HBUS_TARG_WRPTR write
 * in the same MAC-access handshake gen1 uses.  Keep migrate-src/ pristine and
 * do it at the iwl_write32() boundary instead: iwl-io.o's definition is
 * renamed to iwl_write32_real by build.sh, every other object calls this
 * wrapper, and only the doorbell register pays the extra CSR_GP_CNTRL
 * accesses.
 */
extern void iwl_write32_real(struct iwl_trans *trans, u32 ofs, u32 val);

/*
 * Dynamic queue allocation trace.  The HCMD log shows the queue-config
 * command itself succeeding; this shows which command version/flags and which
 * station mask/tid the driver asked for, and what queue id came back.
 */
extern int iwl_trans_txq_alloc_real(struct iwl_trans *trans, u32 flags,
				    u32 sta_mask, u8 tid, int size,
				    unsigned int wdg_timeout);
extern void dma_high_enable(int on);

int iwl_trans_txq_alloc(struct iwl_trans *trans, u32 flags, u32 sta_mask,
			u8 tid, int size, unsigned int wdg_timeout)
{
	u8 ver = trans->conf.queue_alloc_cmd_ver;
	int ret;

	klog("TXQALLOC: ver=%u flags=0x%x sta_mask=0x%x tid=%u size=%d\n",
	     (unsigned int)ver, flags, sta_mask, tid, size);

	dma_high_enable(1);
	ret = iwl_trans_txq_alloc_real(trans, flags, sta_mask, tid, size,
				       wdg_timeout);
	dma_high_enable(0);
	klog("TXQALLOC: ret=%d\n", ret);
	return ret;
}

/*
 * Command trace: HCMD queue 0 is consumed, TX queue 1 is not.  Logging every
 * command (raw id/flags/len and transport return) shows whether ADD_STA /
 * LINK_CONFIG / SCD_QUEUE_CFG were actually sent and accepted, without
 * touching the driver source.
 */
extern int iwl_trans_send_cmd_real(struct iwl_trans *trans,
				   struct iwl_host_cmd *cmd);

int iwl_trans_send_cmd(struct iwl_trans *trans, struct iwl_host_cmd *cmd)
{
	static int traces;
	int ret;

	if (traces < 160) {
		klog("HCMD: id=0x%x flags=0x%x len=%u/%u/%u\n",
		     cmd->id, cmd->flags, cmd->len[0], cmd->len[1], cmd->len[2]);
		traces++;
	}

	ret = iwl_trans_send_cmd_real(trans, cmd);

	if (traces < 160) {
		klog("HCMD: id=0x%x ret=%d\n", cmd->id, ret);
		traces++;
	}

	if (cmd->id == WIDE_ID(DATA_PATH_GROUP, SCD_QUEUE_CONFIG_CMD)) {
		if (cmd->resp_pkt &&
		    iwl_rx_packet_payload_len(cmd->resp_pkt) >=
			    sizeof(struct iwl_tx_queue_cfg_rsp)) {
			struct iwl_tx_queue_cfg_rsp *rsp =
				(void *)cmd->resp_pkt->data;

			klog("QUEUECFG: qid=%u flags=0x%x wr=%u\n",
			     le16_to_cpu(rsp->queue_number),
			     le16_to_cpu(rsp->flags),
			     le16_to_cpu(rsp->write_pointer));
		} else {
			klog("QUEUECFG: ret=%d no/short response\n", ret);
		}
	}
	return ret;
}

void iwl_write32(struct iwl_trans *trans, u32 ofs, u32 val)
{
	static int doorbell_traces;
#ifndef WIFI_DISABLE_DOORBELL_MAC_ACCESS
	u32 gp;
#endif

	if (ofs != HBUS_TARG_WRPTR) {
		iwl_write32_real(trans, ofs, val);
		return;
	}

#ifdef WIFI_DISABLE_DOORBELL_MAC_ACCESS
	iwl_write32_real(trans, ofs, val);
#else
	gp = iwl_read32(trans, CSR_GP_CNTRL);
	iwl_write32_real(trans, CSR_GP_CNTRL,
			 gp | CSR_GP_CNTRL_REG_FLAG_MAC_ACCESS_REQ);
	iwl_write32_real(trans, ofs, val);
	iwl_write32_real(trans, CSR_GP_CNTRL,
			 gp & ~CSR_GP_CNTRL_REG_FLAG_MAC_ACCESS_REQ);
#endif

	if (ofs == 0x460 && ((val >> 16) & 0xff) == 1)
		klog("DBELL_Q1: val=0x%x wr=%u qid=%u\n",
		     val, val & 0xffff, (val >> 16) & 0xff);

	if (doorbell_traces < 8) {
#ifdef WIFI_DISABLE_DOORBELL_MAC_ACCESS
		klog("DBELL: ofs=0x%x val=0x%x (no mac-access handshake)\n",
		     ofs, val);
#else
		klog("DBELL: ofs=0x%x val=0x%x gp=0x%x\n",
		     ofs, val, gp);
#endif
		doorbell_traces++;
	}
}

struct ieee80211_hw *wifi_hw;
/* Only used for a log line; the upstream tree no longer carries this
 * port-specific counter. */
int minios_bss_count;
const u8 *wifi_fw_blob;
struct iwl_trans *wifi_trans;

void minios_set_trans_from_msix_entry(struct msix_entry *e)
{
	struct iwl_trans_pcie *tpc;

	if (!e)
		return;
	tpc = container_of(e - e->entry, struct iwl_trans_pcie, msix_entries[0]);
	if (tpc && tpc->trans)
		wifi_trans = tpc->trans;
}

unsigned int wifi_fw_blob_size;

int wifi_stack_probe_main(const unsigned char *fw, unsigned int len)
{
    static struct pci_bus bus;
    static struct pci_dev pdev;
    unsigned int b, d, f;
    unsigned long long bar0, bar0_size;
    int is64;
    int ret;
    volatile void *hw;
    u32 hw_rev;

    wifi_fw_blob = fw;
    wifi_fw_blob_size = len;
    minios_wifi_mark("wifi-entry");

    if (!pci_find_9560_bdf(&b, &d, &f) ||
        !pci_lookup_9560(&bar0, &bar0_size, &is64)) {
        klog("WIFI: 9560 PCI not found\n");
        return -1;
    }
    if (mmio_map(bar0, bar0_size, &hw) != 0) {
        klog("WIFI: BAR0 map failed\n");
        return -1;
    }

    memset(&bus, 0, sizeof(bus));
    bus.number = b;

    memset(&pdev, 0, sizeof(pdev));
    pdev.bus = &bus;
    pdev.vendor = 0x8086;
    pdev.device = 0x34f0;
    pdev.subsystem_vendor = 0x8086;
    pdev.subsystem_device = 0x0234;
    pdev.devfn = (u16)((d << 3) | (f & 7));
    pdev.irq = 0;
    /*
     * Linux's DMA mask API needs a real mask pointer: dma_set_mask() reads and
     * writes *dev->dma_mask.  The hand-written probe used to run before the
     * whole-file dma-mapping.c port, where a NULL mask is -EIO.
     */
    {
        static u64 minios_dma_mask = 0xFFFFFFFFFFFFFFFFULL;

        pdev.dev.dma_mask = &minios_dma_mask;
        pdev.dev.coherent_dma_mask = minios_dma_mask;
    }

    wifi_bar0 = hw;
    hw_rev = *(volatile u32 *)((unsigned char *)hw + CSR_HW_REV);
    klog("WIFI: BDF %u:%u.%u BAR0 0x%llx rev=0x%x fw=%u\n",
         b, d, f, bar0, hw_rev, len);
    minios_log_flush();

    ret = cfg80211_init();
    minios_wifi_mark("cfg80211-init");
    klog("WIFI: cfg80211_init=%d\n", ret);
    minios_log_flush();
    ret = ieee80211_init();
    minios_wifi_mark("ieee80211-init");
    klog("WIFI: ieee80211_init=%d\n", ret);
    minios_log_flush();
    ret = iwl_drv_init();
    minios_wifi_mark("iwl-drv-init");
    klog("WIFI: iwl_drv_init=%d\n", ret);
    minios_log_flush();
    ret = iwl_mvm_init();
    minios_wifi_mark("iwl-mvm-init");
    klog("WIFI: iwl_mvm_init=%d\n", ret);
    minios_log_flush();
    if (!ret)
        wifi_mvm_started = 1;

    /* The whole device bring-up, exactly as Linux drives it. */
    minios_wifi_mark("pci-probe");
    ret = iwl_pci_gen1_2_probe(&pdev, NULL, &iwl_qu_medium_latency_mac_cfg,
                               (u8 __iomem *)hw, hw_rev);
    minios_wifi_mark("pci-probe-done");
    klog("WIFI: iwl_pci_gen1_2_probe ret=%d\n", ret);
    minios_log_flush();
    if (ret)
        return ret;

    wifi_trans = (struct iwl_trans *)pci_get_drvdata(&pdev);
    /* The op mode (iwl_mvm) owns the mac80211 hw instance.  Upstream keeps
     * it private; the glue may look at iwl_trans::op_mode, which is the
     * struct iwl_mvm the driver allocated in iwl_op_mode_mvm_start(). */
    if (wifi_trans && wifi_trans->op_mode)
        wifi_hw = IWL_OP_MODE_GET_MVM(wifi_trans->op_mode)->hw;
    klog("WIFI: trans=%p hw=%p mvm_started=%d\n", (void *)wifi_trans,
         (void *)wifi_hw, wifi_mvm_started);
    if (wifi_hw)
        klog("WIFI: wiphy=%p\n", (void *)wifi_hw->wiphy);
    minios_log_flush();

    if (wifi_mvm_started) {
        int sret = wifi_scan_realme();

        klog("WIFI: scan/connect ret=%d\n", sret);
        minios_log_flush();
    }
    return 0;
}
