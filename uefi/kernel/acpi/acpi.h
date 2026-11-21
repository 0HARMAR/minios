#ifndef MINIOS_ACPI_H
#define MINIOS_ACPI_H

#include "bootinfo.h"

int acpi_init(const struct minios_boot_info *bi);
void acpi_probe(const struct minios_boot_info *bi);
void acpi_dump_tables(void);
void acpi_dump_madt(void);
void acpi_dump_mcfg(void);

#endif /* MINIOS_ACPI_H */
