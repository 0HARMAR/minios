#ifndef MINIOS_IWL_CSR_H
#define MINIOS_IWL_CSR_H

/*
 * Minimal 9000-series CSR subset needed by M2b.  Offsets are from BAR0;
 * names and bit values follow the upstream iwlwifi iwl-csr.h.
 */

#define IWL_CSR_INT                   0x008u
#define IWL_CSR_INT_MASK              0x00Cu
#define IWL_CSR_FH_INT_STATUS         0x010u
#define IWL_CSR_MAC_SHADOW_REG_CTRL   0x0A8u
#define IWL_CSR_HW_IF_CONFIG_REG      0x000u
#define IWL_CSR_RESET                 0x020u
#define IWL_CSR_GP_CNTRL              0x024u
#define IWL_CSR_HW_REV                0x028u
#define IWL_CSR_GIO_REG               0x03Cu
#define IWL_CSR_MBOX_SET_REG          0x088u
#define IWL_CSR_GIO_CHICKEN_BITS      0x100u
#define IWL_CSR_DBG_HPET_MEM_REG      0x240u
#define IWL_CSR_DBG_LINK_PWR_MGMT_REG 0x250u
#define IWL_CSR_UCODE_DRV_GP1         0x054u
#define IWL_CSR_UCODE_DRV_GP1_CLR     0x05Cu
#define IWL_CSR_UCODE_DRV_GP2         0x060u

/* GP1 clear bits (Linux iwl-csr.h). */
#define IWL_CSR_UCODE_SW_BIT_RFKILL        0x00000002u
#define IWL_CSR_UCODE_DRV_GP1_BIT_CMD_BLOCKED 0x00000004u

/* Host-bus indirect PRPH access (9000 series uses 20-bit PRPH addresses). */
#define IWL_CSR_HBUS_TARG_PRPH_WADDR  0x444u
#define IWL_CSR_HBUS_TARG_PRPH_RADDR  0x448u
#define IWL_CSR_HBUS_TARG_PRPH_WDAT   0x44Cu
#define IWL_CSR_HBUS_TARG_PRPH_RDAT   0x450u
#define IWL_CSR_HBUS_TARG_WRPTR        0x460u

/* CSR_INT bits */
#define IWL_CSR_INT_BIT_ALIVE         0x00000001u
#define IWL_CSR_INT_BIT_HW_ERR        0x20000000u
#define IWL_CSR_INT_BIT_FH_RX         0x80000000u
#define IWL_CSR_INT_BIT_FH_TX         0x08000000u

/* Legacy host-command IDs used by the bring-up tests. */
#define IWL_NVM_ACCESS_CMD            0x0088u

/* CSR_FH_INT_STATUS Rx bits (legacy channel 0/1). */
#define IWL_CSR_FH_INT_RX_MASK        0x00030000u

/* CSR_FH_INT_STATUS Tx bits (both DMA channels are cleared together). */
#define IWL_CSR_FH_INT_TX_MASK        0x00000003u

/* CSR_HW_IF_CONFIG_REG bits */
#define IWL_HW_IF_CONFIG_HAP_WAKE       0x00080000u
#define IWL_HW_IF_CONFIG_PCI_OWN_SET    0x00400000u
#define IWL_HW_IF_CONFIG_WAKE_ME        0x08000000u
#define IWL_HW_IF_CONFIG_WAKE_ME_PCIE   0x10000000u

/* CSR_RESET bits */
#define IWL_RESET_SW_RESET        0x00000080u
#define IWL_RESET_MASTER_DISABLED 0x00000100u
#define IWL_RESET_STOP_MASTER     0x00000200u

/* CSR_GP_CNTRL bits */
#define IWL_GP_CNTRL_MAC_CLOCK_READY 0x00000001u
#define IWL_GP_CNTRL_INIT_DONE       0x00000004u
#define IWL_GP_CNTRL_MAC_ACCESS_REQ  0x00000008u
#define IWL_GP_CNTRL_GOING_TO_SLEEP  0x00000010u

/* CSR_GIO_REG bits */
#define IWL_GIO_L0S_DISABLED 0x00000002u

/* CSR_GIO_CHICKEN_BITS */
#define IWL_GIO_CHICKEN_L1A_NO_L0S_RX 0x00800000u

/* CSR_DBG_HPET_MEM_REG */
#define IWL_DBG_HPET_MEM_VAL 0xFFFF0000u

/* CSR_MBOX_SET_REG */
#define IWL_MBOX_SET_OS_ALIVE 0x00000020u

/* CSR_DBG_LINK_PWR_MGMT_REG */
#define IWL_LINK_PWR_MGMT_DISABLED 0x80000000u

#endif /* MINIOS_IWL_CSR_H */
