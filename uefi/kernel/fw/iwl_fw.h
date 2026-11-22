#ifndef MINIOS_IWL_FW_H
#define MINIOS_IWL_FW_H

#include "bootinfo.h"

#define IWL_FW_TLV_SEC_RT 19u
#define IWL_FW_TLV_SEC_INIT 20u
#define IWL_FW_TLV_PHY_SKU 18u
#define IWL_FW_MAX_SECTIONS 64

/*
 * 9000 uCode section list delimiters (u32 destination addresses).  They are
 * stored like normal sections but carry no code and must stop a loader pass.
 */
#define IWL_FW_SEC_CPU1_CPU2_SEPARATOR 0xFFFFCCCCu
#define IWL_FW_SEC_PAGING_SEPARATOR 0xAAAABBBBu

struct iwl_fw_section {
    unsigned int offset;          /* device destination address */
    unsigned int length;
    const unsigned char *data;
};

struct iwl_fw_image {
    unsigned int type;            /* TLV type (SEC_RT / SEC_INIT) */
    unsigned int phy_config;      /* IWL_UCODE_TLV_PHY_SKU, if present */
    int has_phy_config;
    int count;
    struct iwl_fw_section sec[IWL_FW_MAX_SECTIONS];
};

/* True for the CPU1/CPU2 and non-paged/paging delimiters. */
static inline int iwl_fw_sec_is_separator(const struct iwl_fw_section *sec)
{
    return sec->offset == IWL_FW_SEC_CPU1_CPU2_SEPARATOR ||
           sec->offset == IWL_FW_SEC_PAGING_SEPARATOR;
}

/* Parse one image type. Returns section count, negative on error. */
int iwl_fw_parse(const struct minios_boot_info *bi, unsigned int tlv_type,
                 struct iwl_fw_image *img);

void iwl_fw_dump(const struct iwl_fw_image *img, const char *name);

/* M2a: parse REGULAR + INIT and log their section layout. */
void iwl_fw_probe(const struct minios_boot_info *bi);

#endif /* MINIOS_IWL_FW_H */
