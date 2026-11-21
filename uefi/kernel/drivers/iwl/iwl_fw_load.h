#ifndef MINIOS_IWL_FW_LOAD_H
#define MINIOS_IWL_FW_LOAD_H

struct minios_boot_info;

/*
 * Load the INIT image into the 9560 over the FH DMA service channel.
 * The device must have completed ownership/APM init and the page allocator
 * must be initialized.  REGULAR is deliberately not loaded here: it is
 * fetched only after the INIT image has raised ALIVE.
 */
void iwl_fw_load_probe(const struct minios_boot_info *bi);

/* True if this boot found the 9560 (used for the target auto-reset). */
int iwl_fw_load_hw_seen(void);

#endif /* MINIOS_IWL_FW_LOAD_H */
