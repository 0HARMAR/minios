// SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
// Portions derived from Linux drivers/net/wireless/intel/iwlwifi
// (Copyright (C) Intel Corporation), used under BSD-3-Clause.

/*
 * iwl_fw.c - TLV firmware parser for Qu C0 (gen2) images.
 *
 * Mirrors the relevant parts of Linux iwl-drv.c:
 *   iwl_parse_tlv_firmware(), iwl_store_ucode_sec(),
 *   iwl_pcie_get_num_sections() and the SEC_RT/CPU1_CPU2/PAGING separators.
 *
 * The TLV header layout (fw/file.h) is:
 *   struct iwl_tlv_ucode_header { zero, magic, human[64], ver, build, ignore }
 *   struct iwl_ucode_tlv        { type, length, data[] }  (8 bytes, 4-aligned)
 * and every IWL_UCODE_TLV_SEC_RT payload is one section:
 *   struct fw_sec_parsing { __le32 offset; u8 data[]; }
 */
#include "iwl_drv.h"
#include "log.h"

#include "iwl_csr.h"

#define IWL_TLV_UCODE_MAGIC     0x0a4c5749U
#define IWL_TLV_HDR_SIZE        88U

#define IWL_UCODE_TLV_SEC_RT           19
#define IWL_UCODE_TLV_SEC_INIT         20
#define IWL_UCODE_TLV_PHY_SKU        23
#define IWL_UCODE_TLV_NUM_OF_CPU       27
#define IWL_UCODE_TLV_ENABLED_CAPABILITIES 30
#define IWL_UCODE_TLV_API_CHANGES_SET  29
#define IWL_UCODE_TLV_PAGING           32
#define IWL_UCODE_TLV_FW_VERSION       36
#define IWL_UCODE_TLV_CMD_VERSIONS     48

#define CPU1_CPU2_SEPARATOR_SECTION    0xFFFFCCCCU
#define PAGING_SEPARATOR_SECTION       0xAAAABBBBU

struct iwl_tlv_ucode_header {
    __le32 zero;
    __le32 magic;
    u8 human_readable[64];
    __le32 ver;
    __le32 build;
    __le64 ignore;
} __packed;

struct iwl_ucode_tlv {
    __le32 type;
    __le32 length;
    u8 data[];
} __packed;

struct fw_sec_parsing {
    __le32 offset;
    u8 data[];
} __packed;

/* The TLV data starts after zero/magic/human[64]/ver/build/ignore. */
char iwl_tlv_header_size_check[sizeof(struct iwl_tlv_ucode_header) ==
                               IWL_TLV_HDR_SIZE ? 1 : -1];

struct iwl_dev iwl;

static const u8 *fw_base;
static u32 fw_len;

int iwl_fw_parse(const u8 *fw, u32 size)
{
    const struct iwl_tlv_ucode_header *hdr;
    const u8 *p;
    u32 left;
    u32 i;

    iwl.img.nsec = 0;
    iwl.fw_size = size;

    if (!fw || size < IWL_TLV_HDR_SIZE) {
        klog("IWL: firmware too small (%u bytes)\n", size);
        return -1;
    }

    hdr = (const struct iwl_tlv_ucode_header *)fw;
    if (le32_to_cpu(hdr->magic) != IWL_TLV_UCODE_MAGIC) {
        klog("IWL: bad firmware magic 0x%08x\n", le32_to_cpu(hdr->magic));
        return -2;
    }

    iwl.fw_ver = le32_to_cpu(hdr->ver);
    iwl.fw_build = le32_to_cpu(hdr->build);
    iwl.fw_api = 0;

    klog("IWL: fw hdr ver 0x%08x build 0x%08x\n",
         iwl.fw_ver, iwl.fw_build);
    {
        char human[65];
        u32 h;

        for (h = 0; h < 64; h++)
            human[h] = (char)hdr->human_readable[h];
        human[64] = '\0';
        klog("IWL: fw human '%s', %u bytes\n", human, size);
    }

    fw_base = fw;
    fw_len = size;

    p = fw + IWL_TLV_HDR_SIZE;
    left = size - IWL_TLV_HDR_SIZE;

    while (left >= sizeof(struct iwl_ucode_tlv)) {
        const struct iwl_ucode_tlv *tlv = (const struct iwl_ucode_tlv *)p;
        u32 type = le32_to_cpu(tlv->type);
        u32 len = le32_to_cpu(tlv->length);
        u32 padded = ALIGN(len, 4U);

        if (len > left - sizeof(*tlv) ||
            padded > left - sizeof(*tlv)) {
            klog("IWL: TLV type %u len %u overruns firmware\n", type, len);
            return -3;
        }

        if (type == IWL_UCODE_TLV_API_CHANGES_SET && len == 8) {
            const __le32 *v = (const __le32 *)tlv->data;
            u32 idx = le32_to_cpup(v);

            if (idx < 3)
                iwl.api_flags[idx] = le32_to_cpup(v + 1);
        } else if (type == IWL_UCODE_TLV_ENABLED_CAPABILITIES && len == 8) {
            const __le32 *v = (const __le32 *)tlv->data;
            u32 idx = le32_to_cpup(v);

            if (idx < 4)
                iwl.capa_flags[idx] = le32_to_cpup(v + 1);
        } else if (type == IWL_UCODE_TLV_CMD_VERSIONS &&
                   len % sizeof(struct iwl_fw_cmd_version) == 0) {
            iwl.cmd_versions = tlv->data;
            iwl.n_cmd_versions = len / sizeof(struct iwl_fw_cmd_version);
            klog("IWL: %u command version entries\n", iwl.n_cmd_versions);
        }

        if (type == IWL_UCODE_TLV_SEC_RT) {
            const struct fw_sec_parsing *sec =
                (const struct fw_sec_parsing *)tlv->data;

            if (len < sizeof(__le32)) {
                klog("IWL: short SEC_RT TLV\n");
                return -4;
            }
            if (iwl.img.nsec >= IWL_MAX_FW_SEC) {
                klog("IWL: too many firmware sections\n");
                return -5;
            }
            iwl.img.sec[iwl.img.nsec].data = sec->data;
            iwl.img.sec[iwl.img.nsec].len = len - sizeof(__le32);
            iwl.img.sec[iwl.img.nsec].offset = le32_to_cpu(sec->offset);
            iwl.img.nsec++;
        } else if (type == IWL_UCODE_TLV_NUM_OF_CPU) {
            if (len == sizeof(__le32))
                klog("IWL: TLV num_of_cpu=%u\n", le32_to_cpup(tlv->data));
        } else if (type == IWL_UCODE_TLV_PHY_SKU) {
            if (len >= sizeof(__le32)) {
                iwl.phy_config = le32_to_cpup(tlv->data);
                iwl.has_phy_config = true;
                klog("IWL: PHY_SKU phy_config=0x%08x (type %u step %u dash %u)\n",
                     iwl.phy_config, iwl.phy_config & 0x3,
                     (iwl.phy_config >> 2) & 0x3,
                     (iwl.phy_config >> 4) & 0x3);
            }
        } else if (type == IWL_UCODE_TLV_FW_VERSION) {
            /*
             * Linux iwl-drv.c: three __le32 values -- major (API),
             * minor (build) and local component.  This is the
             * authoritative API number; the TLV header "ver" field is
             * 77 as a single new-style value for this image.
             */
            if (len == 3 * sizeof(__le32)) {
                const __le32 *v = (const __le32 *)tlv->data;

                iwl.fw_api = le32_to_cpup(v);
                iwl.fw_build = le32_to_cpup(v + 1);
                klog("IWL: fw version TLV %u.%08x.%u\n",
                     iwl.fw_api, iwl.fw_build, le32_to_cpup(v + 2));
            }
        }

        p += sizeof(*tlv) + padded;
        left -= sizeof(*tlv) + padded;
    }

    if (iwl.img.nsec == 0) {
        klog("IWL: no SEC_RT sections in firmware\n");
        return -6;
    }

    klog("IWL: %u SEC_RT sections\n", iwl.img.nsec);

    for (i = 0; i < iwl.img.nsec && i < 8; i++)
        klog("IWL:   sec[%u] off 0x%08x len %u\n", i,
             iwl.img.sec[i].offset, iwl.img.sec[i].len);

    /* Fallback for old-style version words if no FW_VERSION TLV. */
    if (iwl.fw_api == 0) {
        if (iwl.fw_ver <= 0xFFU)
            iwl.fw_api = iwl.fw_ver;
        else
            iwl.fw_api = (iwl.fw_ver >> 8) & 0xFFU;
        klog("IWL: fw API from header: %u\n", iwl.fw_api);
    }

    iwl_fw_split_sections();
    return 0;
}

/*
 * Split the SEC_RT list into LMAC / UMAC / paging, exactly like
 * iwl_pcie_get_num_sections(): separators are sections with the magic
 * offsets 0xFFFFCCCC and 0xAAAABBBB.
 */
void iwl_fw_split_sections(void)
{
    u32 i;
    u32 lmac_end = iwl.img.nsec;
    u32 umac_end = iwl.img.nsec;

    iwl.img.lmac_cnt = 0;
    iwl.img.umac_cnt = 0;
    iwl.img.paging_cnt = 0;

    for (i = 0; i < iwl.img.nsec; i++) {
        if (iwl.img.sec[i].offset == CPU1_CPU2_SEPARATOR_SECTION &&
            lmac_end == iwl.img.nsec) {
            lmac_end = i;
            continue;
        }
        if (iwl.img.sec[i].offset == PAGING_SEPARATOR_SECTION &&
            umac_end == iwl.img.nsec) {
            umac_end = i;
        }
    }

    if (lmac_end == iwl.img.nsec) {
        klog("IWL: no CPU1/CPU2 separator; treating all as LMAC\n");
        iwl.img.lmac_cnt = iwl.img.nsec;
        return;
    }

    iwl.img.lmac_cnt = lmac_end;
    if (umac_end != iwl.img.nsec)
        iwl.img.umac_cnt = umac_end - lmac_end - 1;
    else
        iwl.img.umac_cnt = iwl.img.nsec - lmac_end - 1;

    if (umac_end != iwl.img.nsec)
        iwl.img.paging_cnt = iwl.img.nsec - umac_end - 1;

    klog("IWL: sections lmac=%u umac=%u paging=%u\n",
         iwl.img.lmac_cnt, iwl.img.umac_cnt, iwl.img.paging_cnt);
}
