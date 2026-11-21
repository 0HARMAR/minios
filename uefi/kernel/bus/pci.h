#ifndef MINIOS_PCI_H
#define MINIOS_PCI_H

/* Full CF8/CFC scan, one line per function. */
void pci_dump(void);

/* Detailed BAR/capability dump for the Wi-Fi target (or a QEMU NIC). */
void pci_dump_target(void);

/* Find the 9560 on bus 0 and return BAR0 (BAR/MMIO probe). Returns 1 on success. */
int pci_lookup_9560(unsigned long long *bar0_addr,
                    unsigned long long *bar0_size,
                    int *bar0_is64);

/* Public config-space access for the IRQ probe (MSI-X capability, command register). */
unsigned char pci_config_read8(unsigned int bus, unsigned int dev,
                               unsigned int func, unsigned int reg);
unsigned short pci_config_read16(unsigned int bus, unsigned int dev,
                                 unsigned int func, unsigned int reg);
unsigned int pci_config_read32(unsigned int bus, unsigned int dev,
                               unsigned int func, unsigned int reg);
void pci_config_write16(unsigned int bus, unsigned int dev,
                        unsigned int func, unsigned int reg,
                        unsigned short value);
void pci_config_write32(unsigned int bus, unsigned int dev,
                        unsigned int func, unsigned int reg,
                        unsigned int value);

/* Return the capability offset (>= 0x40), or 0 if not present. */
int pci_find_cap(unsigned int bus, unsigned int dev, unsigned int func,
                 unsigned int cap_id);

/* Find the 9560 BDF on bus 0. Returns 1 on success. */
int pci_find_9560_bdf(unsigned int *bus, unsigned int *dev,
                      unsigned int *func);

#endif /* MINIOS_PCI_H */
