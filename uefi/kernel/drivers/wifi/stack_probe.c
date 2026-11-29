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
#include "pcie/gen1_2/internal.h"
#include "mvm/mvm.h"

extern int pci_find_9560_bdf(unsigned int *bus, unsigned int *dev,
                             unsigned int *func);
extern int pci_lookup_9560(unsigned long long *bar0,
                           unsigned long long *size, int *is64);
extern int mmio_map(unsigned long long phys, unsigned long long size,
                    volatile void **virt);
extern void klog(const char *fmt, ...);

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

struct ieee80211_hw *wifi_hw;
/* Only used for a log line; the upstream tree no longer carries this
 * port-specific counter. */
int minios_bss_count;
const u8 *wifi_fw_blob;
struct iwl_trans *wifi_trans;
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

    wifi_bar0 = hw;
    hw_rev = *(volatile u32 *)((unsigned char *)hw + CSR_HW_REV);
    klog("WIFI: BDF %u:%u.%u BAR0 0x%llx rev=0x%x fw=%u\n",
         b, d, f, bar0, hw_rev, len);
    minios_log_flush();

    ret = cfg80211_init();
    klog("WIFI: cfg80211_init=%d\n", ret);
    minios_log_flush();
    ret = ieee80211_init();
    klog("WIFI: ieee80211_init=%d\n", ret);
    minios_log_flush();
    ret = iwl_drv_init();
    klog("WIFI: iwl_drv_init=%d\n", ret);
    minios_log_flush();
    ret = iwl_mvm_init();
    klog("WIFI: iwl_mvm_init=%d\n", ret);
    minios_log_flush();
    if (!ret)
        wifi_mvm_started = 1;

    /* The whole device bring-up, exactly as Linux drives it. */
    ret = iwl_pci_gen1_2_probe(&pdev, NULL, &iwl_qu_medium_latency_mac_cfg,
                               (u8 __iomem *)hw, hw_rev);
    klog("WIFI: iwl_pci_gen1_2_probe ret=%d\n", ret);
    minios_log_flush();
    if (ret)
        return ret;

    wifi_trans = (struct iwl_trans *)pci_get_drvdata(&pdev);
    /* The op mode (iwl_mvm) owns the mac80211 hw instance.  Upstream keeps
     * it private; the glue may look at iwl_trans::op_mode, which is the
     * struct iwl_mvm the driver allocated in iwl_op_mode_mvm_start(). */
    if (wifi_trans && wifi_trans->op_mode)
        wifi_hw = ((struct iwl_mvm *)wifi_trans->op_mode)->hw;
    klog("WIFI: trans=%p hw=%p mvm_started=%d\n", (void *)wifi_trans,
         (void *)wifi_hw, wifi_mvm_started);
    minios_log_flush();

    if (wifi_mvm_started) {
        int sret = wifi_scan_realme();

        klog("WIFI: scan/connect ret=%d\n", sret);
        minios_log_flush();
    }
    return 0;
}
