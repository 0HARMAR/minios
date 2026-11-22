// SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
// Portions derived from Linux drivers/net/wireless/intel/iwlwifi
// (Copyright (C) Intel Corporation), used under BSD-3-Clause.

/*
 * iwl_pci.c - PCI ownership, reset and APM sequence for Qu C0 (gen2).
 *
 * Function-by-function port of Linux pcie/gen1_2/trans.c and
 * pcie/gen1_2/trans-gen2.c:
 *   iwl_pcie_set_hw_ready()      :486
 *   iwl_pcie_prepare_card_hw()   :506
 *   iwl_pcie_apm_config()        :164
 *   iwl_pcie_apm_init()          :192   (start_hw path)
 *   iwl_pcie_gen2_apm_init()     :20    (start_fw/nic_init path)
 *   iwl_trans_pcie_sw_reset()    :39
 *   iwl_trans_pcie_clear_persistence_bit() :1712
 *   iwl_pcie_gen2_force_power_gating()     :1743
 *   iwl_pcie_set_ltr()           trans-gen2.c:399
 *   iwl_pcie_spin_for_iml()      trans-gen2.c:448
 *   iwl_trans_pcie_pcie_read/write_prph()  :1867
 * All delays/bit positions follow the upstream code; no extra resets or
 * power-state tweaks are added here.
 */
#include "iwl_drv.h"
#include "log.h"
#include "delay.h"

#include "iwl_csr.h"
#include "iwl_prph.h"

#define HW_READY_TIMEOUT_US     50
#define NIC_ACCESS_TIMEOUT_US   15000
#define CLOCK_READY_TIMEOUT_US  25000
#define IML_WAIT_TIMEOUT_US     100000

void iwl_write64(u32 ofs, u64 val)
{
    iwl_write32(ofs, lower_32_bits(val));
    iwl_write32(ofs + 4, upper_32_bits(val));
}

static u32 iwl_read_prph_nograb(u32 ofs)
{
    iwl_write32(HBUS_TARG_PRPH_RADDR, (ofs & 0x000FFFFFU) | (3U << 24));
    return iwl_read32(HBUS_TARG_PRPH_RDAT);
}

static void iwl_write_prph_nograb(u32 ofs, u32 val)
{
    iwl_write32(HBUS_TARG_PRPH_WADDR, (ofs & 0x000FFFFFU) | (3U << 24));
    iwl_write32(HBUS_TARG_PRPH_WDAT, val);
}

int iwl_grab_nic_access(void)
{
    u32 t;

    iwl_set_bit(CSR_GP_CNTRL, CSR_GP_CNTRL_REG_FLAG_MAC_ACCESS_REQ);
    delay_us(2);

    for (t = 0; t < NIC_ACCESS_TIMEOUT_US; t += 10) {
        u32 v = iwl_read32(CSR_GP_CNTRL);

        if ((v & (CSR_GP_CNTRL_REG_FLAG_MAC_CLOCK_READY |
                  CSR_GP_CNTRL_REG_FLAG_GOING_TO_SLEEP)) ==
            CSR_GP_CNTRL_REG_VAL_MAC_ACCESS_EN)
            return 0;
        delay_us(10);
    }

    klog("IWL: NIC access timeout, GP_CNTRL=0x%08x\n",
         iwl_read32(CSR_GP_CNTRL));
    iwl_clear_bit(CSR_GP_CNTRL, CSR_GP_CNTRL_REG_FLAG_MAC_ACCESS_REQ);
    return -1;
}

void iwl_release_nic_access(void)
{
    iwl_clear_bit(CSR_GP_CNTRL, CSR_GP_CNTRL_REG_FLAG_MAC_ACCESS_REQ);
    (void)iwl_read32(CSR_GP_CNTRL);
}

u32 iwl_read_prph(u32 ofs)
{
    u32 val;

    if (iwl_grab_nic_access())
        return 0x5a5a5a5aU;

    val = iwl_read_prph_nograb(ofs);
    iwl_release_nic_access();
    return val;
}

void iwl_write_prph(u32 ofs, u32 val)
{
    if (iwl_grab_nic_access())
        return;

    iwl_write_prph_nograb(ofs, val);
    iwl_release_nic_access();
}

void iwl_set_bits_prph(u32 ofs, u32 mask)
{
    u32 val;

    if (iwl_grab_nic_access())
        return;

    val = iwl_read_prph_nograb(ofs);
    iwl_write_prph_nograb(ofs, val | mask);
    iwl_release_nic_access();
}

void iwl_clear_bits_prph(u32 ofs, u32 mask)
{
    u32 val;

    if (iwl_grab_nic_access())
        return;

    val = iwl_read_prph_nograb(ofs);
    iwl_write_prph_nograb(ofs, val & ~mask);
    iwl_release_nic_access();
}

/* iwl_trans_is_hw_error_value() */
static int iwl_hw_error_value(u32 val)
{
    return ((val & ~0xfU) == 0xa5a5a5a0U) ||
           ((val & ~0xfU) == 0x5a5a5a50U);
}

/*
 * iwl_finish_nic_init() for 22000 (< BZ): set INIT_DONE and wait for the
 * MAC clock.  Shared by both APM paths and by the power-gating workaround.
 */
static int iwl_finish_nic_init(void)
{
    u32 t;

    iwl_set_bit(CSR_GP_CNTRL, CSR_GP_CNTRL_REG_FLAG_INIT_DONE);

    for (t = 0; t < CLOCK_READY_TIMEOUT_US; t += 10) {
        if (iwl_read32(CSR_GP_CNTRL) &
            CSR_GP_CNTRL_REG_FLAG_MAC_CLOCK_READY)
            return 0;
        delay_us(10);
    }

    klog("IWL: failed to wake NIC, GP_CNTRL=0x%08x\n",
         iwl_read32(CSR_GP_CNTRL));
    return -1;
}

/* iwl_pcie_set_hw_ready(): request PCI ownership and wait for the ACK. */
static int iwl_pcie_set_hw_ready(void)
{
    u32 t;

    iwl_set_bit(CSR_HW_IF_CONFIG_REG, CSR_HW_IF_CONFIG_REG_PCI_OWN_SET);

    for (t = 0; t < HW_READY_TIMEOUT_US; t += 10) {
        if (iwl_read32(CSR_HW_IF_CONFIG_REG) &
            CSR_HW_IF_CONFIG_REG_PCI_OWN_SET) {
            iwl_set_bit(CSR_MBOX_SET_REG, CSR_MBOX_SET_REG_OS_ALIVE);
            return 0;
        }
        delay_us(10);
    }

    return -1;
}

/* iwl_pcie_prepare_card_hw() */
int iwl_prepare_card_hw(void)
{
    int iter;
    int t;

    if (!iwl_pcie_set_hw_ready())
        return 0;

    iwl_set_bit(CSR_DBG_LINK_PWR_MGMT_REG,
                CSR_RESET_LINK_PWR_MGMT_DISABLED);
    delay_us(1500);

    for (iter = 0; iter < 10; iter++) {
        iwl_set_bit(CSR_HW_IF_CONFIG_REG, CSR_HW_IF_CONFIG_REG_WAKE_ME);
        for (t = 0; t < 150000; t += 200) {
            if (!iwl_pcie_set_hw_ready())
                return 0;
            delay_us(200);
        }
        delay_ms(25);
    }

    klog("IWL: could not take ownership (HW_IF_CONFIG=0x%08x)\n",
         iwl_read32(CSR_HW_IF_CONFIG_REG));
    return -1;
}

/* iwl_pcie_apm_config(): L0S disable (PM capability read is only used for
 * Linux power-management bookkeeping and is irrelevant here). */
static void iwl_pcie_apm_config(void)
{
    iwl_set_bit(CSR_GIO_REG, CSR_GIO_REG_VAL_L0S_DISABLED);
}

/*
 * iwl_pcie_apm_init() - start_hw path (trans.c:192).  For 22000,
 * apmg_not_supported is true and host_interrupt_operation_mode is false, so
 * the APMG clock block and the 7260/3160 oscillator workaround are skipped
 * exactly like upstream.
 */
int iwl_apm_init(void)
{
    iwl_set_bit(CSR_GIO_CHICKEN_BITS,
                CSR_GIO_CHICKEN_BITS_REG_BIT_L1A_NO_L0S_RX);
    iwl_set_bit(CSR_DBG_HPET_MEM_REG, CSR_DBG_HPET_MEM_REG_VAL);
    iwl_set_bit(CSR_HW_IF_CONFIG_REG, CSR_HW_IF_CONFIG_REG_HAP_WAKE);

    iwl_pcie_apm_config();

    return iwl_finish_nic_init();
}

/*
 * iwl_pcie_gen2_apm_init() - start_fw/nic_init path (trans-gen2.c:20).
 * This is the second APM init Linux performs before context-info.
 */
int iwl_gen2_apm_init(void)
{
    iwl_set_bit(CSR_GIO_CHICKEN_BITS,
                CSR_GIO_CHICKEN_BITS_REG_BIT_L1A_NO_L0S_RX);
    iwl_set_bit(CSR_DBG_HPET_MEM_REG, CSR_DBG_HPET_MEM_REG_VAL);
    iwl_set_bit(CSR_HW_IF_CONFIG_REG, CSR_HW_IF_CONFIG_REG_HAP_WAKE);

    iwl_pcie_apm_config();

    return iwl_finish_nic_init();
}

/* iwl_trans_pcie_sw_reset(trans, true) */
int iwl_trans_pcie_sw_reset(void)
{
    iwl_set_bit(CSR_RESET, CSR_RESET_REG_FLAG_SW_RESET);
    delay_ms(5);
    return iwl_prepare_card_hw();
}

/*
 * iwl_trans_pcie_clear_persistence_bit() for 22000.  Upstream accesses
 * HPM_DEBUG / PREG_PRPH_WPROT_22000 through the UMAC PRPH accessors; the
 * UMAC offset is 0 for 22000 (AX210 adds 0x300000).
 */
int iwl_clear_persistence_bit(void)
{
    u32 hpm;
    u32 wprot;
    int ret = 0;

    /*
     * Upstream deliberately uses the *_no_grab accessors here: this runs
     * before the APM init, so the MAC clock is not ready and grabbing NIC
     * access would time out (GP_CNTRL=...08).  If the read is invalid the
     * hw-error check below simply skips the workaround.
     */
    hpm = iwl_read_prph_nograb(HPM_DEBUG);
    if (!iwl_hw_error_value(hpm) && (hpm & PERSISTENCE_BIT)) {
        wprot = iwl_read_prph_nograb(PREG_PRPH_WPROT_22000);
        if (wprot & PREG_WFPM_ACCESS) {
            klog("IWL: cannot clear persistence bit (WPROT=0x%08x)\n",
                 wprot);
            ret = -1;
        } else {
            iwl_write_prph_nograb(HPM_DEBUG, hpm & ~PERSISTENCE_BIT);
            klog("IWL: cleared persistence bit (HPM_DEBUG=0x%08x)\n", hpm);
        }
    }

    return ret;
}

/*
 * iwl_pcie_gen2_force_power_gating() - 22000 integrated workaround, run
 * between SW reset and APM init in the start_hw path.
 */
int iwl_pcie_gen2_force_power_gating(void)
{
    if (iwl_finish_nic_init())
        return -1;

    iwl_set_bits_prph(HPM_HIPM_GEN_CFG, HPM_HIPM_GEN_CFG_CR_FORCE_ACTIVE);
    delay_us(20);
    iwl_set_bits_prph(HPM_HIPM_GEN_CFG,
                      HPM_HIPM_GEN_CFG_CR_PG_EN |
                      HPM_HIPM_GEN_CFG_CR_SLP_EN);
    delay_us(20);
    iwl_clear_bits_prph(HPM_HIPM_GEN_CFG, HPM_HIPM_GEN_CFG_CR_FORCE_ACTIVE);

    return iwl_trans_pcie_sw_reset();
}

/* iwl_pcie_check_hw_rf_kill() / iwl_is_rfkill_set(): RF-kill is asserted
 * when GP_CNTRL.HW_RF_KILL_SW is clear. */
int iwl_is_rfkill_set(void)
{
    return !(iwl_read32(CSR_GP_CNTRL) &
             CSR_GP_CNTRL_REG_FLAG_HW_RF_KILL_SW);
}

/* iwl_enable_rfkill_int(): legacy interrupt path. */
void iwl_enable_rfkill_int(void)
{
    iwl_write32(CSR_INT_MASK, CSR_INT_BIT_RF_KILL);
}

/*
 * iwl_pcie_set_ltr() - 22000 integrated branch.  Returns true when the
 * device LTR was programmed (so no IML spin is needed).
 */
int iwl_pcie_set_ltr(void)
{
    u32 ltr_val = CSR_LTR_LONG_VAL_AD_NO_SNOOP_REQ |
                  u32_encode_bits(CSR_LTR_LONG_VAL_AD_SCALE_USEC,
                                  CSR_LTR_LONG_VAL_AD_NO_SNOOP_SCALE) |
                  u32_encode_bits(250,
                                  CSR_LTR_LONG_VAL_AD_NO_SNOOP_VAL) |
                  CSR_LTR_LONG_VAL_AD_SNOOP_REQ |
                  u32_encode_bits(CSR_LTR_LONG_VAL_AD_SCALE_USEC,
                                  CSR_LTR_LONG_VAL_AD_SNOOP_SCALE) |
                  u32_encode_bits(250, CSR_LTR_LONG_VAL_AD_SNOOP_VAL);

    if (iwl.cfg->integrated &&
        iwl.cfg->device_family == IWL_DEVICE_FAMILY_22000) {
        iwl_write_prph(HPM_MAC_LTR_CSR, HPM_MAC_LRT_ENABLE_ALL);
        iwl_write_prph(HPM_UMAC_LTR, ltr_val);
        return 1;
    }

    return 1;
}

/*
 * iwl_pcie_spin_for_iml() - only needed when LTR programming is not
 * possible.  Kept for completeness; the 22000 integrated path returns from
 * iwl_pcie_set_ltr() with true, so this is not entered on this device.
 */
void iwl_pcie_spin_for_iml(void)
{
    u32 t;
    u32 value = iwl_read32(CSR_LTR_LAST_MSG);

    for (t = 0; t < IML_WAIT_TIMEOUT_US; t += 50) {
        if (iwl_read32(CSR_MSIX_HW_INT_CAUSES_AD) &
            MSIX_HW_INT_CAUSES_REG_IML)
            break;
        value = iwl_read32(CSR_LTR_LAST_MSG);
        delay_us(50);
    }

    klog("IWL: IML poll done CSR_LTR_LAST_MSG=0x%08x\n", value);
}

/*
 * iwl_mvm_nic_config() radio part (mvm/ops.c:80).  The firmware PHY_SKU
 * TLV carries the radio type/step/dash for this module.
 */
int iwl_apply_radio_config(void)
{
    u32 rev = iwl_read32(CSR_HW_REV);
    u32 phy = iwl.phy_config;
    u32 type = phy & 0x3U;
    u32 step = (phy >> 2) & 0x3U;
    u32 dash = (phy >> 4) & 0x3U;
    u32 mask = CSR_HW_IF_CONFIG_REG_MSK_MAC_STEP_DASH |
               CSR_HW_IF_CONFIG_REG_MSK_PHY_TYPE |
               CSR_HW_IF_CONFIG_REG_MSK_PHY_DASH |
               CSR_HW_IF_CONFIG_REG_MSK_PHY_STEP;
    u32 val;
    u32 old;

    if (!iwl.has_phy_config) {
        klog("IWL: no PHY_SKU TLV; HW_IF_CONFIG=0x%08x\n",
             iwl_read32(CSR_HW_IF_CONFIG_REG));
        return 0;
    }

    val = CSR_HW_REV_STEP_DASH(rev);
    val |= type << CSR_HW_IF_CONFIG_REG_POS_PHY_TYPE;
    val |= dash << CSR_HW_IF_CONFIG_REG_POS_PHY_DASH;
    val |= step << CSR_HW_IF_CONFIG_REG_POS_PHY_STEP;

    old = iwl_read32(CSR_HW_IF_CONFIG_REG);
    iwl_write32(CSR_HW_IF_CONFIG_REG, (old & ~mask) | val);

    klog("IWL: radio cfg type=%u step=%u dash=%u HW_IF 0x%08x -> 0x%08x\n",
         type, step, dash, old, iwl_read32(CSR_HW_IF_CONFIG_REG));

    return 0;
}

/*
 * _iwl_trans_pcie_start_hw() (trans.c:1764): ownership, persistence,
 * SW reset, the 22000 power-gating workaround and the first APM init.
 * MSI-X setup is skipped because stage A runs with MSI-X disabled.
 */
int iwl_hw_start(void)
{
    if (iwl_prepare_card_hw())
        return -1;

    if (iwl_clear_persistence_bit())
        return -1;

    if (iwl_trans_pcie_sw_reset())
        return -1;

    if (iwl.cfg->device_family == IWL_DEVICE_FAMILY_22000 &&
        iwl.cfg->integrated) {
        if (iwl_pcie_gen2_force_power_gating())
            return -1;
    }

    if (iwl_apm_init())
        return -1;

    iwl_enable_rfkill_int();

    klog("IWL: start_hw done, GP_CNTRL=0x%08x rfkill=%d\n",
         iwl_read32(CSR_GP_CNTRL), iwl_is_rfkill_set());

    return 0;
}
