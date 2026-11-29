/*
 * uefi_log.c - persist the kernel log as a UEFI non-volatile variable.
 *
 * After ExitBootServices the kernel still runs with identity-mapped physical
 * addresses and no IDT.  This is deliberately best-effort and guarded: it
 * refuses to call runtime services if their code/data live above 4 GiB or the
 * table signature is wrong, so a broken firmware cannot turn the boot into a reset
 * loop before the screen log is visible.
 */
#include "uefi_log.h"
#include "log.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef unsigned short char16;
typedef u64 efi_status;

typedef struct {
    u64 signature;
    u32 revision;
    u32 header_size;
    u32 crc32;
    u32 reserved;
} efi_table_header;

typedef struct {
    u32 data1;
    u16 data2;
    u16 data3;
    u8 data4[8];
} efi_guid;

typedef efi_status (__attribute__((ms_abi)) *efi_set_variable_t)(
    char16 *name, efi_guid *guid, u32 attributes, u64 data_size, void *data);

typedef void (__attribute__((ms_abi)) *efi_reset_system_t)(
    u32 reset_type, efi_status status, u64 data_size, void *data);

typedef efi_status (__attribute__((ms_abi)) *efi_get_variable_t)(
    char16 *name, efi_guid *guid, u32 *attributes,
    unsigned long *data_size, void *data);

typedef struct {
    efi_table_header hdr;
    void *get_time;
    void *set_time;
    void *get_wakeup_time;
    void *set_wakeup_time;
    void *set_virtual_address_map;
    void *convert_pointer;
    efi_get_variable_t get_variable;
    void *get_next_variable_name;
    efi_set_variable_t set_variable;
    void *get_next_high_monotonic_count;
    efi_reset_system_t reset_system;
} efi_runtime_services;

#define EFI_RESET_WARM 1u

#define EFI_RUNTIME_SERVICES_SIGNATURE 0x56524553544E5552ULL
#define EFI_VARIABLE_ATTRS 0x7u /* NV | BOOTSERVICE_ACCESS | RUNTIME_ACCESS */
#define LOW_4GIB 0x100000000ULL
#define PAGE_BYTES 4096ULL

struct efi_mem_desc {
    u32 type;
    u32 pad;
    u64 physical_start;
    u64 virtual_start;
    u64 page_count;
    u64 attributes;
};

#define EFI_RUNTIME_SERVICES_CODE 5u
#define EFI_RUNTIME_SERVICES_DATA 6u

static int runtime_below_4gib(const struct minios_boot_info *bi)
{
    const u8 *base;
    u64 count;
    u64 i;

    if (bi->memory_map == 0 || bi->memory_map_desc_size == 0)
        return 0;

    base = (const u8 *)(unsigned long)bi->memory_map;
    count = bi->memory_map_size / bi->memory_map_desc_size;
    for (i = 0; i < count; i++) {
        const struct efi_mem_desc *d =
            (const struct efi_mem_desc *)(base + i * bi->memory_map_desc_size);

        if (d->type != EFI_RUNTIME_SERVICES_CODE &&
            d->type != EFI_RUNTIME_SERVICES_DATA)
            continue;
        if (d->physical_start >= LOW_4GIB)
            return 0;
        if (d->page_count > (LOW_4GIB - d->physical_start) / PAGE_BYTES)
            return 0;
    }
    return 1;
}

#define EFI_VARIABLE_APPEND_WRITE 0x40u
#define MAX_LOG_BYTES   60000UL
#define MAX_REWRITE_BYTES 30000UL

static unsigned long g_flushed;   /* bytes already present in the variable */
static int g_append_ok = 1;       /* firmware honours APPEND_WRITE */
static int g_log_started;

static const struct minios_boot_info *g_boot_info;

/*
 * EFI variable access for the wireless stack (the vendored iwlwifi UEFI table
 * reader uses these through struct efi).  Returns the raw EFI status:
 * 0 = success, 5 = buffer too small (used to size the first read),
 * 14 = not found, 3 = unsupported.
 */
long minios_efi_get_variable(void *name, void *guid, unsigned int *attr,
                             unsigned long *size, void *data)
{
    efi_runtime_services *rt;
    efi_status status;
    unsigned int local_attr = 0;

    if (!g_boot_info || g_boot_info->runtime_services == 0 ||
        g_boot_info->runtime_services >= LOW_4GIB)
        return 3; /* EFI_UNSUPPORTED */

    rt = (efi_runtime_services *)(unsigned long)g_boot_info->runtime_services;
    if (rt->hdr.signature != EFI_RUNTIME_SERVICES_SIGNATURE ||
        rt->get_variable == (efi_get_variable_t)0)
        return 3;

    status = rt->get_variable((char16 *)name, (efi_guid *)guid,
                              attr ? attr : &local_attr, size, data);
    return (long)status;
}

long minios_efi_set_variable(void *name, void *guid, unsigned int attr,
                             unsigned long size, void *data)
{
    efi_runtime_services *rt;

    if (!g_boot_info || g_boot_info->runtime_services == 0 ||
        g_boot_info->runtime_services >= LOW_4GIB)
        return 3;

    rt = (efi_runtime_services *)(unsigned long)g_boot_info->runtime_services;
    if (rt->hdr.signature != EFI_RUNTIME_SERVICES_SIGNATURE ||
        rt->set_variable == (efi_set_variable_t)0)
        return 3;

    return (long)rt->set_variable((char16 *)name, (efi_guid *)guid, attr,
                                  size, data);
}

void minios_log_set_boot_info(const struct minios_boot_info *bi)
{
    g_boot_info = bi;
}

void minios_log_flush(void)
{
    if (g_boot_info)
        uefi_log_save(g_boot_info);
}

int uefi_log_in_flush;

/*
 * Return to whatever the firmware boots next.  Used by the bring-up image so a
 * test boot always comes back to the installed OS by itself (the UEFI one-shot
 * boot option pointed at this stick), which makes the whole test loop
 * unattended.  ResetSystem is the documented way; the 0xCF9 PCH reset is the
 * fallback if runtime services are not usable.
 */
void minios_uefi_reboot(const struct minios_boot_info *bi)
{
    efi_runtime_services *rt;

    if (bi && bi->runtime_services != 0 && bi->runtime_services < LOW_4GIB) {
        rt = (efi_runtime_services *)(unsigned long)bi->runtime_services;
        if (rt->hdr.signature == EFI_RUNTIME_SERVICES_SIGNATURE &&
            rt->reset_system)
            rt->reset_system(EFI_RESET_WARM, 0, 0, 0);
    }

    __asm__ volatile("outb %0, %1" : : "a"((unsigned char)0x02), "Nd"((unsigned short)0xCF9));
    __asm__ volatile("outb %0, %1" : : "a"((unsigned char)0x06), "Nd"((unsigned short)0xCF9));
    for (;;)
        __asm__ volatile("cli; hlt");
}

static void uefi_log_save_locked(const struct minios_boot_info *bi);

void uefi_log_save(const struct minios_boot_info *bi)
{
    /*
     * klog() now flushes every line; the status line printed at the end of the
     * save path must not re-enter the save path.
     */
    uefi_log_in_flush = 1;
    uefi_log_save_locked(bi);
    uefi_log_in_flush = 0;
}

static void uefi_log_save_locked(const struct minios_boot_info *bi)
{
    static char16 var_name[] = {
        'M', 'i', 'n', 'i', 'O', 'S', 'L', 'o', 'g', 0
    };
    static char16 old_name[] = {
        'M', 'i', 'n', 'i', 'O', 'S', 'M', '0', 'L', 'o', 'g', 0
    };
    static efi_guid guid = {
        0x4D304F53u, 0x0001u, 0x4D30u,
        { 0x9A, 0x4B, 0x4D, 0x30, 0x4C, 0x4F, 0x47, 0x31 }
    };
    efi_runtime_services *rt;
    const char *data;
    unsigned long len;
    efi_status status;

    if (bi->runtime_services == 0 || bi->runtime_services >= LOW_4GIB) {
        klog("UEFI log: no usable runtime services\n");
        return;
    }
    if (!runtime_below_4gib(bi)) {
        klog("UEFI log: runtime code/data above 4 GiB, skipped\n");
        return;
    }

    rt = (efi_runtime_services *)(unsigned long)bi->runtime_services;
    if (rt->hdr.signature != EFI_RUNTIME_SERVICES_SIGNATURE) {
        klog("UEFI log: bad runtime header 0x%llx\n",
             (unsigned long long)rt->hdr.signature);
        return;
    }
    if (rt->set_variable == (efi_set_variable_t)0) {
        klog("UEFI log: SetVariable is NULL\n");
        return;
    }

    data = klog_data(&len);
    if (len > MAX_LOG_BYTES)
        len = MAX_LOG_BYTES;

    /*
     * One variable per boot: delete it on the first flush so appends start
     * from a clean slate instead of growing the previous boot's log.
     * The historical MiniOSM0Log name is dropped at the same time.
     */
    if (!g_log_started) {
        (void)rt->set_variable(old_name, &guid, EFI_VARIABLE_ATTRS, 0, (void *)0);
        (void)rt->set_variable(var_name, &guid, EFI_VARIABLE_ATTRS, 0, (void *)0);
        g_log_started = 1;
        g_flushed = 0;
    }

    status = 0;
    if (len > g_flushed) {
        /*
         * EFI_VARIABLE_APPEND_WRITE turns every flush into a small append of
         * just the new bytes instead of a full rewrite of the whole buffer:
         * with one flush per log line this is the difference between tens of
         * bytes and 15 KiB of NVRAM traffic per line.
         */
        if (g_append_ok) {
            status = rt->set_variable(
                var_name, &guid,
                EFI_VARIABLE_ATTRS | EFI_VARIABLE_APPEND_WRITE,
                (u64)(len - g_flushed), (void *)(data + g_flushed));
            if (status == 0)
                g_flushed = len;
            else
                g_append_ok = 0;
        }
        if (!g_append_ok) {
            /* Firmware without append support: rewrite the newest window. */
            const char *d = data;
            unsigned long l = len;

            if (l > MAX_REWRITE_BYTES) {
                d += l - MAX_REWRITE_BYTES;
                l = MAX_REWRITE_BYTES;
            }
            status = rt->set_variable(var_name, &guid, EFI_VARIABLE_ATTRS,
                                      (u64)l, (void *)d);
            g_flushed = len;
        }
    }

    klog("UEFI log: status=0x%llx len=%u append=%d\n",
         (unsigned long long)status, (unsigned)len, g_append_ok);
}
