/*
 * iwl_port_start.c - A-phase gen2 transport bring-up.
 *
 * SPDX-License-Identifier: GPL-2.0
 *
 * Linux order (pcie/trans-gen2.c, pcie/ctxt-info.c):
 *   open PCI -> prepare card -> APM -> bus master -> clear UCODE_DRV_GP1
 *   -> parse firmware -> radio config -> RX tables -> TX TFD ring
 *   -> context info -> kick CPU -> wait for ALIVE.
 */
#include "iwl_port.h"

#include "iwl_apm.h"
#include "iwl_csr.h"
#include "iwl_fw.h"
#include "iwl_port_rx.h"
#include "iwl_trans.h"
#include "bootinfo.h"
#include "log.h"
#include "pci.h"

#define IWL_PORT_CTXT_CSR_BA  0x40u
#define IWL_PORT_SHADOW_MASK  0x800FFFFFu
#define IWL_PORT_PCI_MEMORY    0x0002u
#define IWL_PORT_PCI_MASTER    0x0004u
#define IWL_PORT_PCI_COMMAND   0x04u

static struct iwl_port_tx g_port_tx;
static int g_port_seen;

static void iwl_port_radio_config(const struct iwl_dev *d,
                                  unsigned int phy_config)
{
    iwl_u32 rev = iwl_read32(d, IWL_CSR_HW_REV);
    iwl_u32 radio_type = phy_config & 0x3u;
    iwl_u32 radio_step = (phy_config >> 2) & 0x3u;
    iwl_u32 radio_dash = (phy_config >> 4) & 0x3u;
    iwl_u32 mask = 0x0000FF0Fu;
    iwl_u32 val;
    iwl_u32 old;

    val = rev & 0xFu;
    val |= radio_type << 10;
    val |= radio_dash << 12;
    val |= radio_step << 14;

    old = iwl_read32(d, IWL_CSR_HW_IF_CONFIG_REG);
    iwl_write32(d, IWL_CSR_HW_IF_CONFIG_REG, (old & ~mask) | val);
    klog("IWL_PORT: radio phy=0x%08x type=%u step=%u dash=%u HW_IF=0x%08x\n",
         phy_config, radio_type, radio_step, radio_dash,
         iwl_read32(d, IWL_CSR_HW_IF_CONFIG_REG));
}

static int iwl_port_clear_ucode_locks(const struct iwl_dev *d)
{
    iwl_u32 before = iwl_read32(d, IWL_CSR_UCODE_DRV_GP1);

    iwl_write32(d, IWL_CSR_UCODE_DRV_GP1_CLR, IWL_CSR_UCODE_SW_BIT_RFKILL);
    iwl_write32(d, IWL_CSR_UCODE_DRV_GP1_CLR,
                IWL_CSR_UCODE_DRV_GP1_BIT_CMD_BLOCKED);
    iwl_write32(d, IWL_CSR_INT, 0xFFFFFFFFu);

    klog("IWL_PORT: UCODE_DRV_GP1 0x%08x -> 0x%08x\n", before,
         iwl_read32(d, IWL_CSR_UCODE_DRV_GP1));
    return 0;
}

int iwl_port_probe(const struct minios_boot_info *bi)
{
    struct iwl_dev d;
    struct iwl_fw_image img;
    unsigned long long free_rbd;
    unsigned long long used_rbd;
    unsigned long long status;
    unsigned long long ctxt_phys;
    unsigned short command;
    int rc;

    g_port_seen = 0;
    rc = iwl_dev_open(&d);
    if (rc != 0) {
        if (rc == -2)
            klog("IWL_PORT: 34F0/Qu not present; A-phase boot skipped\n");
        else
            klog("IWL_PORT: open failed rc=%d\n", rc);
        return rc;
    }
    g_port_seen = 1;

    klog("IWL_PORT: gen2 A-phase start HW_REV=0x%08x\n", d.hw_rev);

    /*
     * The platform layer already ran iwl_apm_probe().  Do not run APM init
     * a second time before context-info: re-initialising an already active
     * MAC/PHY leaves the boot ROM without a valid context kick.
     */
    {
        iwl_u32 gp = iwl_read32(&d, IWL_CSR_GP_CNTRL);

        if ((gp & (IWL_GP_CNTRL_INIT_DONE |
                   IWL_GP_CNTRL_MAC_CLOCK_READY)) ==
            (IWL_GP_CNTRL_INIT_DONE | IWL_GP_CNTRL_MAC_CLOCK_READY)) {
            klog("IWL_PORT: APM already active GP_CNTRL=0x%08x\n", gp);
        } else {
            rc = iwl_prepare_card_hw(&d);
            if (rc != 0) {
                klog("IWL_PORT: prepare_card_hw failed rc=%d\n", rc);
                return rc;
            }
            rc = iwl_apm_init(&d);
            if (rc != 0) {
                klog("IWL_PORT: APM init failed rc=%d\n", rc);
                return rc;
            }
        }
    }

    command = pci_config_read16(d.bus, d.dev, d.func, IWL_PORT_PCI_COMMAND);
    command |= IWL_PORT_PCI_MEMORY | IWL_PORT_PCI_MASTER;
    pci_config_write16(d.bus, d.dev, d.func, IWL_PORT_PCI_COMMAND, command);
    klog("IWL_PORT: PCI command=0x%04x\n",
         pci_config_read16(d.bus, d.dev, d.func, IWL_PORT_PCI_COMMAND));

    iwl_port_clear_ucode_locks(&d);

    rc = iwl_fw_parse(bi, IWL_FW_TLV_SEC_RT, &img);
    if (rc < 0) {
        klog("IWL_PORT: firmware parse failed rc=%d\n", rc);
        return rc;
    }
    klog("IWL_PORT: firmware sections=%d phy_config=0x%08x\n",
         img.count, img.phy_config);
    if (img.has_phy_config)
        iwl_port_radio_config(&d, img.phy_config);

    iwl_set_bits(&d, IWL_CSR_MAC_SHADOW_REG_CTRL, IWL_PORT_SHADOW_MASK);

    rc = iwl_port_rx_prepare(&d);
    if (rc != 0) {
        klog("IWL_PORT: RX table prep failed rc=%d\n", rc);
        return rc;
    }
    rc = iwl_port_rx_dma(&d, &free_rbd, &used_rbd, &status);
    if (rc != 0) {
        klog("IWL_PORT: RX DMA addresses failed rc=%d\n", rc);
        return rc;
    }

    rc = iwl_port_tx_init(&g_port_tx);
    if (rc != 0) {
        klog("IWL_PORT: TX TFD init failed rc=%d\n", rc);
        return rc;
    }
    klog("IWL_PORT: TX ring entries=%u tfd=%u B\n",
         IWL_PORT_TFD_ENTRIES, IWL_PORT_TFD_SIZE);

    rc = iwl_port_ctxt_init(&d, &img, &g_port_tx, free_rbd, used_rbd,
                            status, &ctxt_phys);
    if (rc != 0) {
        klog("IWL_PORT: context init failed rc=%d\n", rc);
        return rc;
    }
    klog("IWL_PORT: context=0x%08x kicked; waiting for ALIVE\n",
         (unsigned int)ctxt_phys);

    rc = iwl_port_rx_wait_alive(&d, 5000);
    if (rc != 0) {
        klog("IWL_PORT: ALIVE failed rc=%d; device left untouched\n", rc);
        return rc;
    }

    klog("IWL_PORT: A-phase ALIVE complete\n");

    /*
     * A2 smoke test: the first command goes through the port TFD ring.
     * SHARED_MEM_CFG is the first host command in the Linux ALIVE path.
     * A response here proves the transport; command policy remains B.
     */
    rc = iwl_port_tx_enqueue(&d, &g_port_tx, 0x00, 0x00, (const void *)0,
                             0, "smem-cfg");
    if (rc != 0) {
        klog("IWL_PORT: first command enqueue failed rc=%d\n", rc);
        return rc;
    }
    rc = iwl_port_rx_wait_smem(&d, 1000);
    if (rc != 0) {
        klog("IWL_PORT: first command no response rc=%d\n", rc);
        return rc;
    }
    klog("IWL_PORT: A2 command transport complete\n");
    return 0;
}

int iwl_port_hw_seen(void)
{
    return g_port_seen;
}
