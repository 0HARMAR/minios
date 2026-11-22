/*
 * iwl_wfpm.c - WFPM AUX MAC ownership for integrated 9560 parts.
 *
 * The 9560 is an integrated CNVi device.  Its PRPH/FH indirect window is only
 * valid while the host owns the WFPM AUX MAC interface.  The owner bit is
 * sticky across NIC-access sections, so it must be claimed once and then only
 * verified.  Rewriting WFPM_CTRL while the owner bit is already set makes the
 * following PRPH reads return 0xa5a5a5a2 and the FH DMA fails before it starts.
 */
#include "iwl_wfpm.h"
#include "iwl_csr.h"
#include "iwl_trans.h"
#include "log.h"

#define IWL_WFPM_CTRL_REG          0xA03030u
#define IWL_WFPM_AUX_IF_MAC_OWNER  0x80000000u
#define IWL_WFPM_GP2               0xA030B4u
#define IWL_WFPM_SENTINEL          0xA5A5A5A2u
#define IWL_PRPH_ADDR_MASK         0x000FFFFFu
#define IWL_PRPH_READ_CMD          (3u << 24)

static iwl_u32 wfpm_prph_read(const struct iwl_dev *d, iwl_u32 addr)
{
    iwl_write32(d, IWL_CSR_HBUS_TARG_PRPH_RADDR,
                (addr & IWL_PRPH_ADDR_MASK) | IWL_PRPH_READ_CMD);
    return iwl_read32(d, IWL_CSR_HBUS_TARG_PRPH_RDAT);
}

static void wfpm_prph_write(const struct iwl_dev *d, iwl_u32 addr,
                            iwl_u32 val)
{
    iwl_write32(d, IWL_CSR_HBUS_TARG_PRPH_WADDR,
                (addr & IWL_PRPH_ADDR_MASK) | IWL_PRPH_READ_CMD);
    iwl_write32(d, IWL_CSR_HBUS_TARG_PRPH_WDAT, val);
}

int iwl_wfpm_claim_locked(const struct iwl_dev *d, int verbose)
{
    iwl_u32 before;
    iwl_u32 control;
    iwl_u32 gp2;
    int wrote = 0;

    before = wfpm_prph_read(d, IWL_WFPM_CTRL_REG);

    /*
     * A read of an unowned AUX block may itself return the sentinel.  Do not
     * preserve that value; write only the owner bit.
     *
     * If the owner bit is already set, do NOT write the register again.  The
     * bit is sticky, and a second write (even of the same value) takes the
     * PRPH/FH window offline until the next full reset.
     */
    if (before == IWL_WFPM_SENTINEL) {
        control = IWL_WFPM_AUX_IF_MAC_OWNER;
        wfpm_prph_write(d, IWL_WFPM_CTRL_REG, control);
        wrote = 1;
    } else if (!(before & IWL_WFPM_AUX_IF_MAC_OWNER)) {
        control = before | IWL_WFPM_AUX_IF_MAC_OWNER;
        wfpm_prph_write(d, IWL_WFPM_CTRL_REG, control);
        wrote = 1;
    } else {
        control = before;
    }

    control = wfpm_prph_read(d, IWL_WFPM_CTRL_REG);
    gp2 = wfpm_prph_read(d, IWL_WFPM_GP2);

    if (control == IWL_WFPM_SENTINEL || gp2 == IWL_WFPM_SENTINEL) {
        klog("IWL: WFPM claim failed before=0x%08x control=0x%08x "
             "GP2=0x%08x wrote=%d\n", before, control, gp2, wrote);
        return -1;
    }

    if (verbose)
        klog("IWL: WFPM claim before=0x%08x now=0x%08x GP2=0x%08x "
             "wrote=%d\n", before, control, gp2, wrote);
    return 0;
}
