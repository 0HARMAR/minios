// SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
// Portions derived from Linux drivers/net/wireless/intel/iwlwifi
// (Copyright (C) Intel Corporation), used under BSD-3-Clause.

/*
 * iwl_probe.c - driver bring-up for Qu C0 (22000 gen2 / JF).
 *
 * The order is a direct translation of Linux:
 *   iwl_pci_gen1_2_probe()          -> iwl_probe()
 *   _iwl_trans_pcie_start_hw()      -> iwl_hw_start()   (iwl_pci.c)
 *   iwl_trans_pcie_gen2_start_fw()  -> iwl_start_fw()
 *   iwl_pcie_gen2_nic_init()        -> inside iwl_start_fw()
 *   iwl_pcie_ctxt_info_init()       -> iwl_ctxt_init()
 * No steps are added, reordered or skipped beyond the MSI-X machinery
 * (stage A runs with MSI-X disabled and polls CSR_INT).
 */
#include "iwl_drv.h"
#include "log.h"
#include "string.h"
#include "delay.h"

#include "iwl_csr.h"
#include "iwl_prph.h"
#include "cmdhdr.h"
#include "commands.h"
#include "system.h"
#include "alive.h"
#include "nvm-reg.h"

#include "pci.h"

/*
 * irq_probe() left MSI-X enabled on the device.  Stage A polls the legacy
 * CSR_INT cause bits, so put the function back into INTx mode first.
 */
static void iwl_pci_use_intx(void)
{
    int cap;
    u16 ctrl;

    cap = pci_find_cap(iwl.bus, iwl.dev, iwl.fn, 0x11);
    if (cap != 0) {
        ctrl = pci_config_read16(iwl.bus, iwl.dev, iwl.fn,
                                 (unsigned int)cap + 2);
        if (ctrl & (1U << 15)) {
            ctrl &= (u16)~(1U << 15);
            pci_config_write16(iwl.bus, iwl.dev, iwl.fn,
                               (unsigned int)cap + 2, ctrl);
            klog("IWL: MSI-X disabled, using INTx cause bits\n");
        }
    }

    cap = pci_find_cap(iwl.bus, iwl.dev, iwl.fn, 0x05);
    if (cap != 0) {
        ctrl = pci_config_read16(iwl.bus, iwl.dev, iwl.fn,
                                 (unsigned int)cap + 2);
        if (ctrl & 1U) {
            ctrl &= (u16)~1U;
            pci_config_write16(iwl.bus, iwl.dev, iwl.fn,
                               (unsigned int)cap + 2, ctrl);
            klog("IWL: MSI disabled\n");
        }
    }
}

static int iwl_read_pci_identity(void)
{
    int is64;
    u64 bar0;
    u64 size;
    volatile void *bar;

    if (!pci_find_9560_bdf(&iwl.bus, &iwl.dev, &iwl.fn)) {
        klog("IWL: target 8086:34F0 not found on bus 0\n");
        return -1;
    }

    if (!pci_lookup_9560(&bar0, &size, &is64)) {
        klog("IWL: BAR0 lookup failed\n");
        return -1;
    }

    if (mmio_map(bar0, size, &bar) != 0) {
        klog("IWL: BAR0 map failed (0x%llx, %llu bytes)\n", bar0, size);
        return -1;
    }

    iwl.bar0 = bar0;
    iwl.bar0_size = (u32)size;
    iwl.mmio = (volatile u8 *)bar;

    iwl_pci_use_intx();

    /* memory space + bus master */
    {
        u16 cmd = pci_config_read16(iwl.bus, iwl.dev, iwl.fn, 0x04);

        if ((cmd & 0x6U) != 0x6U) {
            cmd |= 0x6U;
            pci_config_write16(iwl.bus, iwl.dev, iwl.fn, 0x04, cmd);
            klog("IWL: PCI command 0x%04x (mem+bus master)\n", cmd);
        }
    }

    iwl.hw_rev = iwl_read32(CSR_HW_REV);
    iwl.hw_rf_id = iwl_read32(CSR_HW_RF_ID);
    iwl.hw_if_config = iwl_read32(CSR_HW_IF_CONFIG_REG);
    iwl.hw_rev_step = iwl.hw_rev & 0xF;

    klog("IWL: %02x:%02x.%u BAR0=0x%llx/%u rev=0x%08x rf=0x%08x if=0x%08x\n",
         iwl.bus, iwl.dev, iwl.fn, iwl.bar0, iwl.bar0_size,
         iwl.hw_rev, iwl.hw_rf_id, iwl.hw_if_config);
    klog("IWL: %s, family %u, gen2 %u, mq_rx %u, fw API %u\n",
         iwl.cfg->name, iwl.cfg->device_family, iwl.cfg->gen2 ? 1 : 0,
         iwl.cfg->mq_rx_supported ? 1 : 0, iwl.cfg->ucode_api_max);

    return 0;
}

/*
 * iwl_trans_pcie_gen2_start_fw() prologue + iwl_pcie_gen2_nic_init().
 * The tail (context info, LTR, CPU kick) mirrors trans-gen2.c:558-587.
 */
static int iwl_start_fw(void)
{
    int keep_ram_busy;

    if (iwl_prepare_card_hw())
        return -1;

    iwl_enable_rfkill_int();

    iwl_write32(CSR_INT, 0xFFFFFFFFU);
    iwl_write32(CSR_INT_MASK, 0);

    if (iwl_is_rfkill_set()) {
        klog("IWL: hardware RF kill is set; refusing to load firmware\n");
        return -2;
    }

    iwl_write32(CSR_UCODE_DRV_GP1_CLR, CSR_UCODE_SW_BIT_RFKILL);
    iwl_write32(CSR_UCODE_DRV_GP1_CLR, CSR_UCODE_DRV_GP1_BIT_CMD_BLOCKED);
    iwl_write32(CSR_INT, 0xFFFFFFFFU);

    /* iwl_pcie_gen2_nic_init(): APM again, nic_config, RX, TX, shadow */
    if (iwl_gen2_apm_init())
        return -1;

    iwl_apply_radio_config();

    if (iwl_rx_alloc())
        return -1;
    if (iwl_tx_alloc())
        return -1;

    iwl_set_bit(CSR_MAC_SHADOW_REG_CTRL, 0x800FFFFFU);

    /* iwl_pcie_ctxt_info_init(): interrupt mask + context info + BA */
    if (iwl_ctxt_init())
        return -1;

    /* The order below is trans-gen2.c:571-587: LTR, kick, optional IML. */
    keep_ram_busy = !iwl_pcie_set_ltr();

    iwl_write_prph(UREG_CPU_INIT_RUN, 1);
    klog("IWL: CPU kicked (UREG_CPU_INIT_RUN=1)\n");

    if (keep_ram_busy)
        iwl_pcie_spin_for_iml();

    if (iwl_rx_wait_alive(IWL_TIMEOUT_ALIVE_MS)) {
        klog("IWL: firmware did not reach ALIVE\n");
        return -1;
    }

    klog("IWL: gen2 ALIVE complete\n");
    return 0;
}

/* Prefix of struct iwl_nvm_get_info_rsp, identical for v3 and v4. */
struct iwl_nvm_prefix {
    __le32 flags;
    __le16 nvm_version;
    u8 board_type;
    u8 n_hw_addrs;
    __le32 mac_sku_flags;
    __le32 tx_chains;
    __le32 rx_chains;
} __packed;

static void iwl_flip_mac(u32 a0, u32 a1, u8 *m)
{
    const u8 *p = (const u8 *)&a0;

    m[0] = p[3];
    m[1] = p[2];
    m[2] = p[1];
    m[3] = p[0];

    p = (const u8 *)&a1;
    m[4] = p[1];
    m[5] = p[0];
}

static int iwl_mac_valid(const u8 *m)
{
    return (m[0] | m[1] | m[2] | m[3] | m[4] | m[5]) != 0 &&
           !(m[0] & 1);
}

/* iwl_set_hw_address_from_csr(): strap first, then OTP fallback. */
static void iwl_read_mac_from_csr(void)
{
    u32 base = iwl.cfg->base->mac_addr_from_csr;
    u32 a0;
    u32 a1;

    a0 = iwl_read32(base + 0x08);
    a1 = iwl_read32(base + 0x0c);
    iwl_flip_mac(a0, a1, iwl.mac);
    if (!iwl_mac_valid(iwl.mac)) {
        a0 = iwl_read32(base);
        a1 = iwl_read32(base + 0x04);
        iwl_flip_mac(a0, a1, iwl.mac);
    }

    klog("IWL: MAC %02x:%02x:%02x:%02x:%02x:%02x (CSR 0x%x)%s\n",
         iwl.mac[0], iwl.mac[1], iwl.mac[2], iwl.mac[3], iwl.mac[4],
         iwl.mac[5], base, iwl_mac_valid(iwl.mac) ? "" : " INVALID");
}

/*
 * iwl_run_unified_mvm_ucode() (mvm/fw.c:588) after REPLY_ALIVE:
 *   INIT_EXTENDED_CFG_CMD(IWL_INIT_NVM)
 *   NVM_ACCESS_COMPLETE
 *   phy cfg (unified ucode: no-op)
 *   wait INIT_COMPLETE_NOTIF
 *   iwl_get_nvm() -> NVM_GET_INFO
 */
static int iwl_unified_init(void)
{
    struct iwl_init_extended_cfg_cmd init_cfg;
    struct iwl_nvm_access_complete_cmd nvm_done;
    struct iwl_nvm_get_info nvm_get;
    const struct iwl_nvm_prefix *p;
    u8 resp[1024];
    u16 rlen = 0;
    u32 expected;
    int ret;

    memset(&init_cfg, 0, sizeof(init_cfg));
    init_cfg.init_flags = cpu_to_le32(BIT(IWL_INIT_NVM));

    klog("IWL: INIT_EXTENDED_CFG_CMD (NVM)\n");
    ret = iwl_cmd_send_sync(WIDE_ID(SYSTEM_GROUP, INIT_EXTENDED_CFG_CMD),
                            &init_cfg, sizeof(init_cfg),
                            (void *)0, 0, (u16 *)0);
    if (ret) {
        klog("IWL: INIT_EXTENDED_CFG failed %d\n", ret);
        return ret;
    }

    memset(&nvm_done, 0, sizeof(nvm_done));
    klog("IWL: NVM_ACCESS_COMPLETE\n");
    ret = iwl_cmd_send_sync(
        WIDE_ID(REGULATORY_AND_NVM_GROUP, NVM_ACCESS_COMPLETE),
        &nvm_done, sizeof(nvm_done), (void *)0, 0, (u16 *)0);
    if (ret) {
        klog("IWL: NVM_ACCESS_COMPLETE failed %d\n", ret);
        return ret;
    }

    ret = iwl_cmd_wait_init_complete(2000);
    if (ret) {
        klog("IWL: INIT_COMPLETE wait failed %d\n", ret);
        return ret;
    }

    memset(&nvm_get, 0, sizeof(nvm_get));
    ret = iwl_cmd_send_sync(WIDE_ID(REGULATORY_AND_NVM_GROUP, NVM_GET_INFO),
                            &nvm_get, sizeof(nvm_get),
                            resp, sizeof(resp), &rlen);
    klog("IWL: NVM_GET_INFO ret=%d len=%u\n", ret, rlen);
    if (ret)
        return ret;

    expected = iwl_has_api(48) ?
               (u32)sizeof(struct iwl_nvm_get_info_rsp) :
               (u32)sizeof(struct iwl_nvm_get_info_rsp_v3);
    klog("IWL: NVM rsp expected %u (v4=%d), got %u\n",
         expected, iwl_has_api(48), rlen);

    if (rlen < sizeof(*p)) {
        klog("IWL: NVM response too short\n");
        return -1;
    }

    p = (const struct iwl_nvm_prefix *)resp;
    iwl.nvm_flags = le32_to_cpu(p->flags);
    iwl.nvm_version = le16_to_cpu(p->nvm_version);
    iwl.mac_sku_flags = le32_to_cpu(p->mac_sku_flags);
    iwl.tx_chains = le32_to_cpu(p->tx_chains);
    iwl.rx_chains = le32_to_cpu(p->rx_chains);
    if (rlen >= 24)
        iwl.nvm_lar = le32_to_cpup((const __le32 *)(resp + 20));

    klog("IWL: NVM flags=0x%08x ver=0x%04x addrs=%u sku=0x%08x "
         "tx=0x%x rx=0x%x lar=%u\n",
         iwl.nvm_flags, iwl.nvm_version, p->n_hw_addrs,
         iwl.mac_sku_flags, iwl.tx_chains, iwl.rx_chains, iwl.nvm_lar);

    iwl_read_mac_from_csr();
    return 0;
}

int iwl_probe(const u8 *fw, u32 fw_size)
{
    iwl.cfg = &iwl_qu_medium_latency_mac_cfg;

    klog("IWL: iwlwifi bring-up for Qu C0 (34F0/0234)\n");

    if (iwl_read_pci_identity())
        return -1;

    if (!fw || fw_size < 128) {
        klog("IWL: no firmware blob in BootInfo (WIFI9.UC); stop after PCI\n");
        return 0;
    }

    if (iwl_fw_parse(fw, fw_size))
        return -1;

    if (iwl.fw_api < iwl.cfg->ucode_api_min ||
        iwl.fw_api > iwl.cfg->ucode_api_max) {
        klog("IWL: firmware API %u outside supported %u..%u\n",
             iwl.fw_api, iwl.cfg->ucode_api_min, iwl.cfg->ucode_api_max);
        return -1;
    }

    if (iwl_hw_start())
        return -1;

    if (iwl_start_fw())
        return -1;

    if (iwl_unified_init())
        return -1;

    return iwl_scan_run();
}
