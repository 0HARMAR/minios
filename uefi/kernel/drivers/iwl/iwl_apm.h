#ifndef MINIOS_IWL_APM_H
#define MINIOS_IWL_APM_H

struct minios_boot_info;
struct iwl_dev;

int iwl_prepare_card_hw(struct iwl_dev *d);
int iwl_apm_init(struct iwl_dev *d);
int iwl_sw_reset(struct iwl_dev *d);
int iwl_apm_stop_master(struct iwl_dev *d);

/* NIC-access handshake, exported for the FH firmware loader. */
int iwl_grab_nic_access(struct iwl_dev *d);
void iwl_release_nic_access(struct iwl_dev *d);

/* Full M2b probe: open, ownership, optional reset, APM init, verify. */
void iwl_apm_probe(const struct minios_boot_info *bi);

#endif /* MINIOS_IWL_APM_H */
