/*
 * acpi.c - ACPI ACPI 1.0/2.0 table discovery.
 *
 * The target exposes ACPI 1.0 (RSDP rev 0, RSDT, no XSDT); QEMU OVMF does the
 * same.  XSDT is still handled when present.  Tables are read-only; ACPI does
 * not switch to ECAM, program the IOAPIC or reclaim ACPI memory.
 */
#include "acpi.h"
#include "apic.h"
#include "log.h"
#include "string.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;

#define LOW_4GIB 0x100000000ULL
#define MAX_TABLE_LEN (4u * 1024u * 1024u)

struct acpi_header {
    char signature[4];
    u32 length;
    u8 revision;
    u8 checksum;
    char oem_id[6];
    char oem_table_id[8];
    u32 oem_revision;
    u32 creator_id;
    u32 creator_revision;
} __attribute__((packed));

static const u8 *g_table;
static u32 g_table_len;
static u32 g_entry_size;
static u32 g_entry_count;

static const struct acpi_header *g_madt;
static const struct acpi_header *g_mcfg;
static const struct acpi_header *g_fadt;
static const struct acpi_header *g_dsdt;

static int acpi_checksum(const u8 *base, u32 length)
{
    u8 sum = 0;
    u32 i;

    for (i = 0; i < length; i++)
        sum = (u8)(sum + base[i]);
    return sum == 0;
}

static const u8 *acpi_table_ptr(u64 address)
{
    if (address == 0 || address + sizeof(struct acpi_header) > LOW_4GIB)
        return (const u8 *)0;
    return (const u8 *)(unsigned long)address;
}

int acpi_init(const struct minios_boot_info *bi)
{
    const u8 *r = bi->acpi_rsdp_copy;
    const struct acpi_header *h;
    char oem[7];
    u8 revision;
    u32 rsdt;
    u64 xsdt = 0;
    u64 table_addr;
    int entry_size;
    int csum;

    if (bi->acpi_rsdp_size < 20 ||
        memcmp(r, "RSD PTR ", 8) != 0) {
        klog("ACPI: no valid RSDP copy\n");
        return -1;
    }

    revision = r[15];
    memcpy(&rsdt, r + 16, 4);
    if (revision >= 2)
        memcpy(&xsdt, r + 24, 8);

    csum = acpi_checksum(r, revision >= 2 ? 36u : 20u);
    memcpy(oem, r + 9, 6);
    oem[6] = '\0';

    if (revision >= 2 && xsdt != 0) {
        table_addr = xsdt;
        entry_size = 8;
    } else {
        table_addr = rsdt;
        entry_size = 4;
    }

    klog("ACPI: RSDP rev=%u oem=%s rsdt=0x%x xsdt=0x%llx csum=%s\n",
         revision, oem, rsdt, xsdt, csum ? "OK" : "BAD");

    if (table_addr == 0) {
        klog("ACPI: RSDT/XSDT address is zero\n");
        return -2;
    }
    if (table_addr + sizeof(struct acpi_header) > LOW_4GIB) {
        klog("ACPI: RSDT/XSDT above 4 GiB; unsupported\n");
        return -3;
    }

    h = (const struct acpi_header *)(unsigned long)table_addr;
    if (memcmp(h->signature, entry_size == 8 ? "XSDT" : "RSDT", 4) != 0) {
        char sig[5];

        memcpy(sig, h->signature, 4);
        sig[4] = '\0';
        klog("ACPI: expected RSDT/XSDT, found %s\n", sig);
        return -4;
    }
    if (h->length < sizeof(struct acpi_header) ||
        h->length > MAX_TABLE_LEN ||
        table_addr + h->length > LOW_4GIB) {
        klog("ACPI: RSDT/XSDT length %u invalid\n", h->length);
        return -5;
    }

    csum = acpi_checksum((const u8 *)h, h->length);
    klog("ACPI: %s len=%u entries=%u csum=%s\n",
         entry_size == 8 ? "XSDT" : "RSDT", h->length,
         (h->length - (u32)sizeof(struct acpi_header)) / (u32)entry_size,
         csum ? "OK" : "BAD");

    g_table = (const u8 *)h;
    g_table_len = h->length;
    g_entry_size = (u32)entry_size;
    g_entry_count =
        (h->length - (u32)sizeof(struct acpi_header)) / (u32)entry_size;
    return 0;
}

void acpi_dump_tables(void)
{
    const u8 *entries;
    u32 i;
    u32 shown = 0;

    if (g_table == (const u8 *)0 || g_table_len < sizeof(struct acpi_header))
        return;

    entries = g_table + sizeof(struct acpi_header);
    for (i = 0; i < g_entry_count && shown < 16; i++) {
        u64 address;
        const struct acpi_header *h;
        const u8 *p;
        char signature[5];
        char oem[7];
        int csum;

        if (g_entry_size == 8)
            memcpy(&address, entries + (u64)i * 8, 8);
        else {
            u32 a32;

            memcpy(&a32, entries + (u64)i * 4, 4);
            address = a32;
        }

        p = acpi_table_ptr(address);
        if (p == (const u8 *)0)
            continue;
        h = (const struct acpi_header *)p;
        if (h->length < sizeof(struct acpi_header) ||
            h->length > MAX_TABLE_LEN ||
            address + h->length > LOW_4GIB)
            continue;

        memcpy(signature, h->signature, 4);
        signature[4] = '\0';
        memcpy(oem, h->oem_id, 6);
        oem[6] = '\0';
        csum = acpi_checksum(p, h->length);

        klog("ACPI: %s len=%u oem=%s csum=%s\n", signature, h->length,
             oem, csum ? "OK" : "BAD");

        if (memcmp(signature, "APIC", 4) == 0)
            g_madt = h;
        else if (memcmp(signature, "MCFG", 4) == 0)
            g_mcfg = h;
        else if (memcmp(signature, "FACP", 4) == 0)
            g_fadt = h;
        else if (memcmp(signature, "DSDT", 4) == 0)
            g_dsdt = h;

        shown++;
    }

    if (g_fadt != (const struct acpi_header *)0)
        klog("ACPI: FADT len=%u\n", g_fadt->length);
    if (g_dsdt != (const struct acpi_header *)0)
        klog("ACPI: DSDT len=%u\n", g_dsdt->length);
}

void acpi_dump_madt(void)
{
    const u8 *p;
    const u8 *entry;
    const u8 *end;
    u32 local_apic = 0;
    u32 ioapic = 0;
    u32 iso = 0;
    u32 x2apic = 0;
    u32 lapic_addr = 0;
    u32 ioapic_addr = 0;
    u32 ioapic_gsi = 0;
    u32 ioapic_id = 0;

    if (g_madt == (const struct acpi_header *)0) {
        klog("ACPI: no MADT (APIC) table\n");
        return;
    }
    if (g_madt->length < 44) {
        klog("ACPI: MADT too short\n");
        return;
    }

    p = (const u8 *)g_madt;
    memcpy(&lapic_addr, p + 36, 4);
    entry = p + 44;
    end = p + g_madt->length;

    while (entry + 2 <= end) {
        u8 type = entry[0];
        u8 length = entry[1];

        if (length < 2 || entry + length > end)
            break;

        switch (type) {
        case 0: /* processor local APIC */
            local_apic++;
            break;
        case 1: /* IOAPIC */
            if (ioapic == 0) {
                ioapic_id = entry[2];
                memcpy(&ioapic_addr, entry + 4, 4);
                memcpy(&ioapic_gsi, entry + 8, 4);
            }
            ioapic++;
            break;
        case 2: /* interrupt source override */
            iso++;
            break;
        case 9: /* x2APIC */
            x2apic++;
            break;
        default:
            break;
        }
        entry += length;
    }

    klog("ACPI: MADT lapic=%u ioapic=%u iso=%u x2apic=%u "
         "lapic_base=0x%x (MSR APIC base=0x%llx id=%u)\n",
         local_apic, ioapic, iso, x2apic, lapic_addr, apic_base(),
         apic_id());

    if (ioapic != 0)
        klog("ACPI: IOAPIC id=%u addr=0x%x gsi_base=%u\n",
             ioapic_id, ioapic_addr, ioapic_gsi);
}

void acpi_dump_mcfg(void)
{
    const u8 *p;
    const u8 *entry;
    u32 count;
    u32 i;

    if (g_mcfg == (const struct acpi_header *)0) {
        klog("ACPI: no MCFG table\n");
        return;
    }
    if (g_mcfg->length < 44) {
        klog("ACPI: MCFG too short\n");
        return;
    }

    count = (g_mcfg->length - 44) / 16;
    klog("ACPI: MCFG entries=%u\n", count);
    p = (const u8 *)g_mcfg;
    entry = p + 44;

    for (i = 0; i < count && i < 4; i++) {
        u64 base;
        u16 segment;
        u8 start_bus;
        u8 end_bus;

        memcpy(&base, entry + 0, 8);
        memcpy(&segment, entry + 8, 2);
        start_bus = entry[10];
        end_bus = entry[11];

        klog("ACPI: MCFG[%u] base=0x%llx seg=%u bus=%u..%u\n",
             i, base, segment, start_bus, end_bus);
        entry += 16;
    }
}

void acpi_probe(const struct minios_boot_info *bi)
{
    klog("ACPI: table discovery\n");

    if (acpi_init(bi) != 0) {
        klog("ACPI: table discovery failed\n");
        return;
    }

    acpi_dump_tables();
    acpi_dump_madt();
    acpi_dump_mcfg();
    klog("ACPI: tables parsed\n");
}
