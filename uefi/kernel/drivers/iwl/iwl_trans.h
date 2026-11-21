#ifndef MINIOS_IWL_TRANS_H
#define MINIOS_IWL_TRANS_H

typedef unsigned int iwl_u32;
typedef unsigned long long iwl_u64;

struct iwl_dev {
    unsigned int bus;
    unsigned int dev;
    unsigned int func;
    iwl_u64 bar0;
    iwl_u64 bar0_size;
    volatile void *mmio;
    iwl_u32 hw_rev;
    iwl_u32 pci_cmd_old;
    iwl_u32 pci_cmd_new;
};

/* Find 9560 on bus 0, enable memory/bus-master, map BAR0.  0 on success. */
int iwl_dev_open(struct iwl_dev *d);

iwl_u32 iwl_read32(const struct iwl_dev *d, iwl_u32 offset);
void iwl_write32(const struct iwl_dev *d, iwl_u32 offset, iwl_u32 value);
void iwl_set_bits(const struct iwl_dev *d, iwl_u32 offset, iwl_u32 bits);
void iwl_clear_bits(const struct iwl_dev *d, iwl_u32 offset, iwl_u32 bits);

/*
 * Poll until (read & mask) == (bits & mask), or timeout_us elapses.
 * Returns 0 on success, -1 on timeout.  last is optional.
 */
int iwl_poll_bits_mask(const struct iwl_dev *d, iwl_u32 offset,
                       iwl_u32 bits, iwl_u32 mask, unsigned int timeout_us,
                       iwl_u32 *last);

#endif /* MINIOS_IWL_TRANS_H */
