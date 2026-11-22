#ifndef MINIOS_IWL_GEN2_H
#define MINIOS_IWL_GEN2_H

struct minios_boot_info;

/*
 * Boot the Qu C0 / JF gen2 image through context-info DRAM.
 *
 * This replaces the 9000 FH service-channel loader for the 34F0 CNVi part:
 * the firmware sections are copied into DRAM, their addresses are written
 * into CSR_CTXT_INFO_BA, and the embedded CPU is kicked through
 * UREG_CPU_INIT_RUN.  ALIVE is then collected from the RFH queue.
 */
void iwl_gen2_probe(const struct minios_boot_info *bi);

/* True if this boot found the 34F0/Qu device. */
int iwl_gen2_hw_seen(void);

#endif /* MINIOS_IWL_GEN2_H */
