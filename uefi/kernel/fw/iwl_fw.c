/*
 * iwl_fw.c - split the iwlwifi TLV container into loadable sections.
 *
 * M2a is read-only: it parses SEC_RT (REGULAR) and SEC_INIT and reports where
 * each section must be placed on the device.  The payload of a section TLV
 * starts with a little-endian destination address; the bytes after that
 * address are copied by the FH loader in M2c.
 *
 * This file intentionally does not touch the device, allocate DMA or program
 * interrupts.  It only walks the BootInfo firmware blob.
 */
#include "iwl_fw.h"
#include "log.h"
#include "string.h"

typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long long u64;

#define IWL_FW_MAGIC 0x0A4C5749u
#define IWL_TLV_ALIGN 4u

struct iwl_fw_header {
    u32 zero;
    u32 magic;
    char human[64];
    u32 ver;
    u32 build;
    u64 ignore;
} __attribute__((packed));

enum {
    IWL_FW_ERR_ARG = -1,
    IWL_FW_ERR_NO_FW = -2,
    IWL_FW_ERR_HEADER = -3,
    IWL_FW_ERR_TLV = -4,
    IWL_FW_ERR_TOO_MANY = -5
};

static u32 get_le32(const u8 *p)
{
    u32 value;

    memcpy(&value, p, sizeof(value));
    return value;
}

static const char *iwl_fw_error(int err)
{
    switch (err) {
    case IWL_FW_ERR_ARG: return "bad argument";
    case IWL_FW_ERR_NO_FW: return "firmware not loaded";
    case IWL_FW_ERR_HEADER: return "bad firmware header";
    case IWL_FW_ERR_TLV: return "malformed TLV";
    case IWL_FW_ERR_TOO_MANY: return "too many sections";
    default: return "unknown error";
    }
}

int iwl_fw_parse(const struct minios_boot_info *bi, unsigned int tlv_type,
                 struct iwl_fw_image *img)
{
    const u8 *base;
    const struct iwl_fw_header *hdr;
    u64 offset;
    u64 size;
    int count = 0;

    if (img == (struct iwl_fw_image *)0)
        return IWL_FW_ERR_ARG;

    memset(img, 0, sizeof(*img));
    img->type = tlv_type;

    if (bi == (const struct minios_boot_info *)0 || bi->fw_base == 0 ||
        bi->fw_size == 0)
        return IWL_FW_ERR_NO_FW;

    base = (const u8 *)(unsigned long)bi->fw_base;
    size = bi->fw_size;
    if (size < sizeof(*hdr))
        return IWL_FW_ERR_HEADER;

    hdr = (const struct iwl_fw_header *)base;
    if (hdr->zero != 0 || hdr->magic != IWL_FW_MAGIC)
        return IWL_FW_ERR_HEADER;

    offset = sizeof(*hdr);
    while (offset + 8 <= size) {
        u32 type;
        u32 length;
        u64 advance;

        type = get_le32(base + offset);
        length = get_le32(base + offset + 4);

        if ((u64)length > size - offset - 8)
            return IWL_FW_ERR_TLV;

        if (type == IWL_FW_TLV_PHY_SKU && length >= 4) {
            img->phy_config = get_le32(base + offset + 8);
            img->has_phy_config = 1;
        }

        if (type == tlv_type) {
            /* The first four bytes are the device destination address. */
            if (length < 4)
                return IWL_FW_ERR_TLV;
            if (count >= IWL_FW_MAX_SECTIONS)
                return IWL_FW_ERR_TOO_MANY;

            img->sec[count].offset = get_le32(base + offset + 8);
            img->sec[count].length = length - 4;
            img->sec[count].data = base + offset + 12;
            count++;
        }

        advance = 8 + (((u64)length + IWL_TLV_ALIGN - 1) &
                       ~(u64)(IWL_TLV_ALIGN - 1));
        /* A valid last TLV normally includes its alignment padding.  Do not
         * reject a file whose final padding was omitted. */
        if (advance > size - offset)
            break;
        offset += advance;
    }

    img->count = count;
    return count;
}

void iwl_fw_dump(const struct iwl_fw_image *img, const char *name)
{
    const char *label = name != (const char *)0 ? name : "image";
    u64 total = 0;
    int data = 0;
    int separators = 0;
    int cpu1 = 0;
    int cpu2 = 0;
    int paging = 0;
    int group = 0;               /* 0: CPU1, 1: CPU2, 2: paging */
    int i;

    if (img == (const struct iwl_fw_image *)0)
        return;

    klog("IWL: %s (TLV %u): %d section(s)\n", label, img->type, img->count);
    for (i = 0; i < img->count; i++) {
        const struct iwl_fw_section *sec = &img->sec[i];

        if (sec->offset == IWL_FW_SEC_CPU1_CPU2_SEPARATOR) {
            separators++;
            group = 1;
            klog("IWL:   [%d] separator CPU1/CPU2 (dst 0x%08x)\n",
                 i, sec->offset);
            continue;
        }
        if (sec->offset == IWL_FW_SEC_PAGING_SEPARATOR) {
            separators++;
            group = 2;
            klog("IWL:   [%d] separator non-paged/paging (dst 0x%08x)\n",
                 i, sec->offset);
            continue;
        }

        data++;
        total += sec->length;
        if (img->type == IWL_FW_TLV_SEC_RT) {
            if (group == 0)
                cpu1++;
            else if (group == 1)
                cpu2++;
            else
                paging++;
        }
        klog("IWL:   [%d] dst 0x%08x len %u\n", i, sec->offset,
             sec->length);
    }

    if (img->type == IWL_FW_TLV_SEC_RT)
        klog("IWL: %s: %d data + %d separator(s); CPU1=%d CPU2=%d paging=%d\n",
             label, data, separators, cpu1, cpu2, paging);
    else
        klog("IWL: %s: %d data section(s), %d separator(s)\n",
             label, data, separators);
    klog("IWL: %s total %llu data bytes\n", label, total);
}

void iwl_fw_probe(const struct minios_boot_info *bi)
{
    struct iwl_fw_image regular;
    struct iwl_fw_image init;
    int n_regular;
    int n_init;

    if (bi == (const struct minios_boot_info *)0 || bi->fw_base == 0 ||
        bi->fw_size == 0) {
        klog("IWL: firmware not loaded; skip section parse\n");
        return;
    }

    klog("IWL: firmware %s, %llu bytes, read-only section parse\n",
         bi->fw_name, bi->fw_size);

    n_regular = iwl_fw_parse(bi, IWL_FW_TLV_SEC_RT, &regular);
    if (n_regular < 0) {
        klog("IWL: REGULAR parse failed: %s (%d)\n",
             iwl_fw_error(n_regular), n_regular);
    } else if (n_regular == 0) {
        klog("IWL: REGULAR (TLV %u) missing\n", IWL_FW_TLV_SEC_RT);
    } else {
        iwl_fw_dump(&regular, "REGULAR");
    }

    n_init = iwl_fw_parse(bi, IWL_FW_TLV_SEC_INIT, &init);
    if (n_init < 0) {
        klog("IWL: INIT parse failed: %s (%d)\n",
             iwl_fw_error(n_init), n_init);
    } else if (n_init == 0) {
        klog("IWL: INIT (TLV %u) missing\n", IWL_FW_TLV_SEC_INIT);
    } else {
        iwl_fw_dump(&init, "INIT");
    }

    if (n_regular > 0 && n_init > 0)
        klog("IWL: section layout OK (no device access)\n");
    else
        klog("IWL: incomplete firmware image (regular=%d init=%d)\n",
             n_regular, n_init);
}
