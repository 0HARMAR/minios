/*
 * iwl_apm.c - M2b: take ownership of the 9560, reset if needed, APM init.
 *
 * Sequence follows the 9000-series (integrated, apmg_not_supported) path in
 * upstream iwlwifi:
 *   iwl_pcie_prepare_card_hw()
 *   iwl_pcie_apm_init()
 *     -> iwl_pcie_apm_config()
 *     -> iwl_trans_activate_nic()
 * No firmware is downloaded and no DMA is started here.
 */
#include "iwl_apm.h"
#include "iwl_trans.h"
#include "iwl_csr.h"
#include "delay.h"
#include "log.h"
#include "uefi_log.h"

#define HW_READY_TIMEOUT_US 50
#define NIC_ACCESS_TIMEOUT_US 15000
#define WAKE_ITER_TIMEOUT_US 150000
#define MAC_CLOCK_TIMEOUT_US 25000
#define MASTER_DISABLE_TIMEOUT_US 100
#define RESET_SETTLE_MS 6

/* Persist a small progress marker before each risky step.  If the target
 * resets during M2b, the last marker in MiniOSLog tells us where it stopped. */
static void m2b_stage(const struct minios_boot_info *bi, const char *name)
{
    klog("IWL: M2b stage: %s\n", name);
    uefi_log_save(bi);
}

static int iwl_set_hw_ready(struct iwl_dev *d, iwl_u32 *last)
{
    int rc;

    iwl_set_bits(d, IWL_CSR_HW_IF_CONFIG_REG, IWL_HW_IF_CONFIG_PCI_OWN_SET);
    rc = iwl_poll_bits_mask(d, IWL_CSR_HW_IF_CONFIG_REG,
                            IWL_HW_IF_CONFIG_PCI_OWN_SET,
                            IWL_HW_IF_CONFIG_PCI_OWN_SET,
                            HW_READY_TIMEOUT_US, last);
    if (rc == 0)
        iwl_set_bits(d, IWL_CSR_MBOX_SET_REG, IWL_MBOX_SET_OS_ALIVE);
    return rc;
}

int iwl_prepare_card_hw(struct iwl_dev *d)
{
    iwl_u32 value = 0;
    int rc;
    int iter;

    rc = iwl_set_hw_ready(d, &value);
    if (rc == 0) {
        klog("IWL: ownership ready (HW_IF=0x%08x), OS_ALIVE set\n", value);
        return 0;
    }

    klog("IWL: ownership not ready (HW_IF=0x%08x); WAKE_ME retry\n", value);
    iwl_set_bits(d, IWL_CSR_DBG_LINK_PWR_MGMT_REG,
                 IWL_LINK_PWR_MGMT_DISABLED);
    delay_ms(1);

    for (iter = 0; iter < 10; iter++) {
        unsigned int t;

        iwl_set_bits(d, IWL_CSR_HW_IF_CONFIG_REG, IWL_HW_IF_CONFIG_WAKE_ME);
        for (t = 0; t < WAKE_ITER_TIMEOUT_US; t += 200) {
            rc = iwl_set_hw_ready(d, &value);
            if (rc == 0) {
                klog("IWL: ownership ready after retry %d (HW_IF=0x%08x)\n",
                     iter, value);
                return 0;
            }
            delay_us(200);
        }
        delay_ms(25);
    }

    klog("IWL: ownership timeout (HW_IF=0x%08x)\n", value);
    return -1;
}

int iwl_apm_stop_master(struct iwl_dev *d)
{
    iwl_u32 value = 0;
    int rc;

    iwl_set_bits(d, IWL_CSR_RESET, IWL_RESET_STOP_MASTER);
    rc = iwl_poll_bits_mask(d, IWL_CSR_RESET, IWL_RESET_MASTER_DISABLED,
                            IWL_RESET_MASTER_DISABLED,
                            MASTER_DISABLE_TIMEOUT_US, &value);
    if (rc != 0)
        klog("IWL: master disable timeout (CSR_RESET=0x%08x)\n", value);
    else
        klog("IWL: bus master stopped (CSR_RESET=0x%08x)\n", value);
    return rc;
}

int iwl_sw_reset(struct iwl_dev *d)
{
    iwl_u32 before = iwl_read32(d, IWL_CSR_RESET);
    iwl_u32 after = 0;
    int rc;

    iwl_set_bits(d, IWL_CSR_RESET, IWL_RESET_SW_RESET);
    delay_ms(RESET_SETTLE_MS);

    /* The SW_RESET bit is self-clearing on this family; poll it, but keep
     * going even if the readback never clears. */
    rc = iwl_poll_bits_mask(d, IWL_CSR_RESET, 0, IWL_RESET_SW_RESET,
                            20000, &after);
    if (rc == 0)
        klog("IWL: SW reset done CSR_RESET 0x%08x -> 0x%08x\n",
             before, after);
    else
        klog("IWL: SW reset settle timeout CSR_RESET 0x%08x -> 0x%08x\n",
             before, after);
    return 0;
}

int iwl_grab_nic_access(struct iwl_dev *d)
{
    iwl_u32 value = 0;
    int rc;

    iwl_set_bits(d, IWL_CSR_GP_CNTRL, IWL_GP_CNTRL_MAC_ACCESS_REQ);
    delay_us(2);
    rc = iwl_poll_bits_mask(d, IWL_CSR_GP_CNTRL,
                            IWL_GP_CNTRL_MAC_CLOCK_READY,
                            IWL_GP_CNTRL_MAC_CLOCK_READY |
                                IWL_GP_CNTRL_GOING_TO_SLEEP,
                            NIC_ACCESS_TIMEOUT_US, &value);
    if (rc != 0) {
        klog("IWL: NIC access timeout (CSR_GP_CNTRL=0x%08x)\n", value);
        iwl_clear_bits(d, IWL_CSR_GP_CNTRL, IWL_GP_CNTRL_MAC_ACCESS_REQ);
        return -1;
    }
    klog("IWL: NIC access acquired (CSR_GP_CNTRL=0x%08x)\n", value);
    return 0;
}

void iwl_release_nic_access(struct iwl_dev *d)
{
    iwl_clear_bits(d, IWL_CSR_GP_CNTRL, IWL_GP_CNTRL_MAC_ACCESS_REQ);
    (void)iwl_read32(d, IWL_CSR_GP_CNTRL);
}

int iwl_apm_init(struct iwl_dev *d)
{
    iwl_u32 value = 0;
    int rc;

    /*
     * 9000 integrated: apmg_not_supported, so there are no APMG prph writes
     * in apm_init.  The remaining writes match iwl_pcie_apm_init() and
     * iwl_pcie_apm_config() for this family.  They are direct CSR writes:
     * upstream does not grab NIC access before iwl_trans_activate_nic(),
     * because MAC_CLOCK_READY is not set until INIT_DONE is written.
     */
    iwl_set_bits(d, IWL_CSR_GIO_CHICKEN_BITS,
                 IWL_GIO_CHICKEN_L1A_NO_L0S_RX);
    iwl_set_bits(d, IWL_CSR_DBG_HPET_MEM_REG, IWL_DBG_HPET_MEM_VAL);
    iwl_set_bits(d, IWL_CSR_HW_IF_CONFIG_REG, IWL_HW_IF_CONFIG_HAP_WAKE);
    iwl_set_bits(d, IWL_CSR_GIO_REG, IWL_GIO_L0S_DISABLED);

    /* iwl_trans_activate_nic(): D0U -> D0A, then wait for the MAC clock. */
    iwl_set_bits(d, IWL_CSR_GP_CNTRL, IWL_GP_CNTRL_INIT_DONE);
    delay_us(2);
    rc = iwl_poll_bits_mask(d, IWL_CSR_GP_CNTRL,
                            IWL_GP_CNTRL_MAC_CLOCK_READY,
                            IWL_GP_CNTRL_MAC_CLOCK_READY,
                            MAC_CLOCK_TIMEOUT_US, &value);
    if (rc != 0) {
        klog("IWL: MAC clock timeout (CSR_GP_CNTRL=0x%08x)\n", value);
        iwl_clear_bits(d, IWL_CSR_GP_CNTRL, IWL_GP_CNTRL_INIT_DONE);
        return -1;
    }

    klog("IWL: MAC clock ready (CSR_GP_CNTRL=0x%08x)\n", value);

    /*
     * Now that the device is active, verify the normal NIC-access handshake
     * used by the FH/command paths in M2c.  A failure here is logged but does
     * not invalidate the completed APM init.
     */
    if (iwl_grab_nic_access(d) == 0)
        iwl_release_nic_access(d);
    else
        klog("IWL: NIC access handshake failed after APM init\n");

    return 0;
}

void iwl_apm_probe(const struct minios_boot_info *bi)
{
    struct iwl_dev d;
    iwl_u32 hw_if;
    iwl_u32 gp;
    iwl_u32 reset;
    iwl_u32 rev;
    int rc;

    (void)bi;

    klog("IWL: M2b ownership/reset/APM\n");
    m2b_stage(bi, "enter");

    rc = iwl_dev_open(&d);
    if (rc == -2) {
        klog("IWL: 9560 not present; M2b skipped\n");
        m2b_stage(bi, "skip-no-device");
        return;
    }
    if (rc != 0) {
        klog("IWL: device open failed rc=%d\n", rc);
        m2b_stage(bi, "open-failed");
        return;
    }
    m2b_stage(bi, "open");

    klog("IWL: 9560 %02x:%02x.%x BAR0=0x%llx size=%llu\n",
         d.bus, d.dev, d.func, d.bar0, d.bar0_size);
    klog("IWL: PCI command 0x%04x -> 0x%04x (memory only)\n",
         d.pci_cmd_old, d.pci_cmd_new);
    klog("IWL: HW_REV=0x%08x\n", d.hw_rev);

    hw_if = iwl_read32(&d, IWL_CSR_HW_IF_CONFIG_REG);
    gp = iwl_read32(&d, IWL_CSR_GP_CNTRL);
    reset = iwl_read32(&d, IWL_CSR_RESET);
    klog("IWL: initial HW_IF=0x%08x GP_CNTRL=0x%08x CSR_RESET=0x%08x\n",
         hw_if, gp, reset);
    m2b_stage(bi, "initial-read");

    rc = iwl_prepare_card_hw(&d);
    if (rc != 0) {
        klog("IWL: ownership failed; stop master + SW reset + retry\n");
        (void)iwl_apm_stop_master(&d);
        (void)iwl_sw_reset(&d);
        rc = iwl_prepare_card_hw(&d);
        m2b_stage(bi, "prepare-retry");
    } else {
        m2b_stage(bi, "prepare");
    }
    if (rc != 0) {
        klog("IWL: M2b FAILED: ownership not acquired\n");
        m2b_stage(bi, "ownership-failed");
        return;
    }

    m2b_stage(bi, "apm-start");
    rc = iwl_apm_init(&d);
    if (rc != 0) {
        klog("IWL: M2b FAILED: APM init rc=%d\n", rc);
        m2b_stage(bi, "apm-failed");
        return;
    }
    m2b_stage(bi, "apm-done");

    rev = iwl_read32(&d, IWL_CSR_HW_REV);
    gp = iwl_read32(&d, IWL_CSR_GP_CNTRL);
    klog("IWL: after APM: HW_REV=0x%08x GP_CNTRL=0x%08x\n", rev, gp);
    klog("IWL: HW_REV %s; MAC_CLOCK_READY=%u INIT_DONE=%u\n",
         rev == d.hw_rev ? "unchanged" : "CHANGED",
         (gp & IWL_GP_CNTRL_MAC_CLOCK_READY) ? 1u : 0u,
         (gp & IWL_GP_CNTRL_INIT_DONE) ? 1u : 0u);
    klog("IWL: M2b OK: ownership + APM init complete (no firmware)\n");
}
