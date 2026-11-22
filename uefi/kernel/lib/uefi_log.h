#ifndef MINIOS_UEFI_LOG_H
#define MINIOS_UEFI_LOG_H

#include "bootinfo.h"

/*
 * Persist the kernel log as a non-volatile UEFI variable
 * (vendor GUID 4d304f53-0001-4d30-9a4b-4d304c4f4731, name MiniOSLog).
 * Best effort: failures are logged and never halt the probe.
 */
void uefi_log_save(const struct minios_boot_info *bi);

/*
 * Best-effort warm reset through UEFI Runtime Services.  Used only by the
 * target bring-up kernel after the log has been persisted, so a halt does not
 * require a manual power cycle.  It does not return on success.
 */
void uefi_reset_now(const struct minios_boot_info *bi);

/*
 * Query the UEFI PNVM variable size without loading it.  Returns 0 when the
 * variable exists (or is at least queryable), -1 otherwise.  Used only for
 * diagnostics until the PNVM loader is implemented.
 */
int uefi_pnvm_probe(const struct minios_boot_info *bi, unsigned long *size_out);

#endif /* MINIOS_UEFI_LOG_H */
