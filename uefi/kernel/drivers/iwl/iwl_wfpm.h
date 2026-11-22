#ifndef MINIOS_IWL_WFPM_H
#define MINIOS_IWL_WFPM_H

struct iwl_dev;

/*
 * Claim the WFPM AUX MAC interface.  The caller must already hold NIC access;
 * this helper never grabs or releases it.  This matters on the integrated
 * 9560: the PRPH/FH window is only usable while the AUX owner was claimed in
 * the current NIC-access section.
 *
 * verbose != 0 logs the control value on success; failures are always logged.
 * Returns 0 on success, -1 if the device still returns the 0xa5a5a5a2
 * sentinel for the control register.
 */
int iwl_wfpm_claim_locked(const struct iwl_dev *d, int verbose);

#endif /* MINIOS_IWL_WFPM_H */
