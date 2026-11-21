#ifndef MINIOS_MMIO_PROBE_H
#define MINIOS_MMIO_PROBE_H

#include "bootinfo.h"

/* Map BAR0 above 4 GiB, read CSRs and run a high-RAM mapping self-test. */
void mmio_probe(const struct minios_boot_info *bi);

#endif /* MINIOS_MMIO_PROBE_H */
