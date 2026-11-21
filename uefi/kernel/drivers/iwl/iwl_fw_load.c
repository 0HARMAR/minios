/*
 * iwl_fw_load.c - download the INIT firmware image over the FH DMA channel.
 *
 * This is the M2c bring-up step.  It follows the 8000-family loader used for
 * the 9560:
 *   - release the embedded CPU reset through PRPH,
 *   - feed each firmware section through FH service channel 9,
 *   - update FH_UCODE_LOAD_STATUS after each section,
 *   - stop at the CPU1/CPU2 and non-paged/paging separators.
 *
 * REGULAR is not loaded here.  On this device INIT must run first and raise
 * ALIVE; REGULAR can only be downloaded after that handshake.
 */
#include "iwl_fw_load.h"
#include "iwl_apm.h"
#include "iwl_csr.h"
#include "iwl_fw.h"
#include "iwl_trans.h"
#include "dma.h"
#include "delay.h"
#include "log.h"
#include "pci.h"
#include "string.h"
#include "uefi_log.h"

#define IWL_FH_MEM_LOWER_BOUND 0x1000u
#define IWL_FH_SRVC_CHNL 9u
#define IWL_FH_SRVC_LOWER_BOUND (IWL_FH_MEM_LOWER_BOUND + 0x9C8u)
#define IWL_FH_TFDIB_LOWER_BOUND (IWL_FH_MEM_LOWER_BOUND + 0x900u)
#define IWL_FH_TCSR_LOWER_BOUND (IWL_FH_MEM_LOWER_BOUND + 0xD00u)
#define IWL_FH_TSSR_LOWER_BOUND (IWL_FH_MEM_LOWER_BOUND + 0xEA0u)

#define IWL_FH_SRVC_CHNL_SRAM_ADDR_REG(ch) \
    (IWL_FH_SRVC_LOWER_BOUND + ((ch) - 9u) * 4u)
#define IWL_FH_TFDIB_CTRL0_REG(ch) \
    (IWL_FH_TFDIB_LOWER_BOUND + 8u * (ch))
#define IWL_FH_TFDIB_CTRL1_REG(ch) \
    (IWL_FH_TFDIB_LOWER_BOUND + 8u * (ch) + 4u)
#define IWL_FH_TCSR_CHNL_TX_CONFIG_REG(ch) \
    (IWL_FH_TCSR_LOWER_BOUND + 0x20u * (ch))
#define IWL_FH_TCSR_CHNL_TX_BUF_STS_REG(ch) \
    (IWL_FH_TCSR_LOWER_BOUND + 0x20u * (ch) + 8u)
#define IWL_FH_TSSR_TX_STATUS_REG (IWL_FH_TSSR_LOWER_BOUND + 0x010u)
#define IWL_FH_TSSR_CHNL_IDLE(ch) ((1u << (ch)) << 16)

#define IWL_FH_UCODE_LOAD_STATUS 0x1AF0u
#define IWL_FH_MEM_TB_MAX_LENGTH 0x00020000u
#define IWL_FH_FALLBACK_CHUNK    0x00001000u

#define IWL_FH_TX_CONFIG_PAUSE 0x00000000u
#define IWL_FH_TX_CONFIG_ENABLE 0x80000000u
#define IWL_FH_TX_CONFIG_CIRQ_HOST_ENDTFD 0x00100000u
#define IWL_FH_TX_BUF_VALID 0x00100003u

#define IWL_PRPH_ADDR_MASK 0x000FFFFFu
#define IWL_PRPH_READ_CMD  (3u << 24)
#define IWL_RELEASE_CPU_RESET 0x300Cu
#define IWL_RELEASE_CPU_RESET_BIT 0x01000000u

/* Addresses in this window need LMPM_CHICK's extended-space bit. */
#define IWL_FW_MEM_EXTENDED_START 0x00040000u
#define IWL_FW_MEM_EXTENDED_END   0x00057FFFu
#define IWL_LMPM_CHICK            0xA01FF8u
#define IWL_LMPM_CHICK_EXTENDED   0x00000001u

#define IWL_FW_CHUNK_TIMEOUT_US 100000u
#define IWL_FW_ACCESS_TIMEOUT_US 15000u

static int g_iwl_9560_seen;
static const struct minios_boot_info *g_bi;

int iwl_fw_load_hw_seen(void)
{
    return g_iwl_9560_seen;
}

/* Persist the current stage before touching the FH path, so a hang still
 * leaves the last reached section/chunk in MiniOSLog. */
static void fw_save(void)
{
    if (g_iwl_9560_seen && g_bi != (const struct minios_boot_info *)0)
        uefi_log_save(g_bi);
}

static void iwl_prph_write(const struct iwl_dev *d, iwl_u32 addr, iwl_u32 val)
{
    iwl_write32(d, IWL_CSR_HBUS_TARG_PRPH_WADDR,
                (addr & IWL_PRPH_ADDR_MASK) | IWL_PRPH_READ_CMD);
    iwl_write32(d, IWL_CSR_HBUS_TARG_PRPH_WDAT, val);
}

static iwl_u32 iwl_prph_read(const struct iwl_dev *d, iwl_u32 addr)
{
    iwl_write32(d, IWL_CSR_HBUS_TARG_PRPH_RADDR,
                (addr & IWL_PRPH_ADDR_MASK) | IWL_PRPH_READ_CMD);
    return iwl_read32(d, IWL_CSR_HBUS_TARG_PRPH_RDAT);
}

static void iwl_prph_set_bits_locked(const struct iwl_dev *d, iwl_u32 addr,
                                     iwl_u32 bits)
{
    iwl_prph_write(d, addr, iwl_prph_read(d, addr) | bits);
}

static void iwl_prph_clear_bits_locked(const struct iwl_dev *d, iwl_u32 addr,
                                       iwl_u32 bits)
{
    iwl_prph_write(d, addr, iwl_prph_read(d, addr) & ~bits);
}

static void iwl_fw_complete(const struct iwl_dev *d)
{
    /* Acknowledge the FH Tx cause and the summary interrupt bit. */
    iwl_write32(d, IWL_CSR_FH_INT_STATUS, IWL_CSR_FH_INT_TX_MASK);
    iwl_write32(d, IWL_CSR_INT, IWL_CSR_INT_BIT_FH_TX);
}

static int iwl_fw_wait_chunk(const struct iwl_dev *d)
{
    unsigned int t;
    iwl_u32 inta = 0;

    for (t = 0; t <= IWL_FW_CHUNK_TIMEOUT_US; t += 10) {
        inta = iwl_read32(d, IWL_CSR_INT);
        if ((inta & IWL_CSR_INT_BIT_HW_ERR) != 0) {
            klog("IWL: FH DMA error (CSR_INT=0x%08x)\n", inta);
            iwl_fw_complete(d);
            return -1;
        }
        if ((inta & IWL_CSR_INT_BIT_FH_TX) != 0)
            break;
        delay_us(10);
    }

    if ((inta & IWL_CSR_INT_BIT_FH_TX) == 0) {
        klog("IWL: FH DMA timeout CSR_INT=0x%08x FH_INT=0x%08x "
             "TSSR=0x%08x BUF=0x%08x\n",
             inta, iwl_read32(d, IWL_CSR_FH_INT_STATUS),
             iwl_read32(d, IWL_FH_TSSR_TX_STATUS_REG),
             iwl_read32(d, IWL_FH_TCSR_CHNL_TX_BUF_STS_REG(IWL_FH_SRVC_CHNL)));
        return -1;
    }

    iwl_fw_complete(d);
    return 0;
}

static int iwl_fw_load_chunk(const struct iwl_dev *d, iwl_u32 dst,
                             iwl_u64 phys, iwl_u32 len)
{
    int extended = (dst >= IWL_FW_MEM_EXTENDED_START &&
                    dst <= IWL_FW_MEM_EXTENDED_END);
    int rc;

    if (iwl_grab_nic_access((struct iwl_dev *)d) != 0)
        return -1;

    if (extended)
        iwl_prph_set_bits_locked(d, IWL_LMPM_CHICK,
                                 IWL_LMPM_CHICK_EXTENDED);

    iwl_write32(d, IWL_FH_TCSR_CHNL_TX_CONFIG_REG(IWL_FH_SRVC_CHNL),
                IWL_FH_TX_CONFIG_PAUSE);
    iwl_write32(d, IWL_FH_SRVC_CHNL_SRAM_ADDR_REG(IWL_FH_SRVC_CHNL), dst);
    iwl_write32(d, IWL_FH_TFDIB_CTRL0_REG(IWL_FH_SRVC_CHNL),
                (iwl_u32)phys);
    iwl_write32(d, IWL_FH_TFDIB_CTRL1_REG(IWL_FH_SRVC_CHNL),
                ((iwl_u32)((phys >> 32) & 0xFu) << 28) | len);
    iwl_write32(d, IWL_FH_TCSR_CHNL_TX_BUF_STS_REG(IWL_FH_SRVC_CHNL),
                IWL_FH_TX_BUF_VALID);
    iwl_write32(d, IWL_FH_TCSR_CHNL_TX_CONFIG_REG(IWL_FH_SRVC_CHNL),
                IWL_FH_TX_CONFIG_ENABLE |
                    IWL_FH_TX_CONFIG_CIRQ_HOST_ENDTFD);

    iwl_release_nic_access((struct iwl_dev *)d);

    rc = iwl_fw_wait_chunk(d);

    if (extended) {
        if (iwl_grab_nic_access((struct iwl_dev *)d) == 0) {
            iwl_prph_clear_bits_locked(d, IWL_LMPM_CHICK,
                                       IWL_LMPM_CHICK_EXTENDED);
            iwl_release_nic_access((struct iwl_dev *)d);
        }
    }

    if (rc != 0)
        klog("IWL: chunk dst=0x%08x len=%u phys=0x%llx failed\n",
             dst, len, phys);
    return rc;
}

static int iwl_fw_load_section(const struct iwl_dev *d,
                               const struct iwl_fw_section *sec)
{
    unsigned int chunk = IWL_FH_MEM_TB_MAX_LENGTH;
    unsigned long long phys = 0;
    void *buf;
    unsigned int offset;
    int rc = 0;

    if (sec->length == 0)
        return 0;

    if (chunk > sec->length)
        chunk = sec->length;

    buf = dma_alloc(chunk, 4096, &phys);
    if (buf == (void *)0) {
        chunk = IWL_FH_FALLBACK_CHUNK;
        if (chunk > sec->length)
            chunk = sec->length;
        buf = dma_alloc(chunk, 4096, &phys);
        if (buf == (void *)0)
            return -1;
    }

    for (offset = 0; offset < sec->length; offset += chunk) {
        unsigned int copy = chunk;

        if (copy > sec->length - offset)
            copy = sec->length - offset;
        memcpy(buf, sec->data + offset, copy);
        dma_barrier();
        rc = iwl_fw_load_chunk(d, sec->offset + offset, phys, copy);
        if (rc != 0)
            break;
    }

    dma_free(buf, chunk);
    return rc;
}

static int iwl_fw_update_status(const struct iwl_dev *d, iwl_u32 value)
{
    if (iwl_grab_nic_access((struct iwl_dev *)d) != 0)
        return -1;
    iwl_write32(d, IWL_FH_UCODE_LOAD_STATUS, value);
    iwl_release_nic_access((struct iwl_dev *)d);
    return 0;
}

static int iwl_fw_load_cpu(const struct iwl_dev *d,
                           const struct iwl_fw_image *img,
                           int cpu, int *first)
{
    int shift = cpu == 1 ? 0 : 16;
    int i;
    int last = 0;
    iwl_u32 sec_num = 1;
    iwl_u32 val;
    int rc;

    if (cpu != 1)
        (*first)++;

    for (i = *first; i < img->count; i++) {
        const struct iwl_fw_section *sec = &img->sec[i];

        last = i;
        if (iwl_fw_sec_is_separator(sec)) {
            klog("IWL: CPU%d stops at separator [%d] dst=0x%08x\n",
                 cpu, i, sec->offset);
            break;
        }

        klog("IWL: CPU%d section [%d] dst=0x%08x len=%u\n",
             cpu, i, sec->offset, sec->length);
        fw_save();
        rc = iwl_fw_load_section(d, sec);
        if (rc != 0) {
            fw_save();
            return rc;
        }

        if (iwl_grab_nic_access((struct iwl_dev *)d) != 0)
            return -1;
        val = iwl_read32(d, IWL_FH_UCODE_LOAD_STATUS);
        val |= sec_num << shift;
        iwl_write32(d, IWL_FH_UCODE_LOAD_STATUS, val);
        iwl_release_nic_access((struct iwl_dev *)d);

        sec_num = (sec_num << 1) | 1u;
    }

    *first = last;

    val = cpu == 1 ? 0x0000FFFFu : 0xFFFFFFFFu;
    if (iwl_fw_update_status(d, val) != 0)
        return -1;

    klog("IWL: CPU%d load status=0x%08x\n", cpu, val);
    return 0;
}

static int iwl_fw_load_init(const struct iwl_dev *d,
                             const struct iwl_fw_image *img)
{
    int first = 0;
    int rc;

    if (iwl_grab_nic_access((struct iwl_dev *)d) != 0)
        return -1;
    iwl_prph_write(d, IWL_RELEASE_CPU_RESET, IWL_RELEASE_CPU_RESET_BIT);
    iwl_release_nic_access((struct iwl_dev *)d);
    klog("IWL: CPU reset released\n");
    fw_save();

    rc = iwl_fw_load_cpu(d, img, 1, &first);
    if (rc != 0)
        return rc;
    rc = iwl_fw_load_cpu(d, img, 2, &first);
    return rc;
}

void iwl_fw_load_probe(const struct minios_boot_info *bi)
{
    struct iwl_dev d;
    struct iwl_fw_image init;
    unsigned int command;
    iwl_u32 gp;
    int n;
    int rc;

    klog("IWL: firmware download (INIT over FH DMA)\n");
    g_bi = bi;

    if (bi == (const struct minios_boot_info *)0 || bi->fw_base == 0 ||
        bi->fw_size == 0) {
        klog("IWL: firmware not loaded; download skipped\n");
        return;
    }

    rc = iwl_dev_open(&d);
    if (rc == -2) {
        klog("IWL: 9560 not present; download skipped\n");
        return;
    }
    if (rc != 0) {
        klog("IWL: device open failed rc=%d; download skipped\n", rc);
        return;
    }
    g_iwl_9560_seen = 1;

    gp = iwl_read32(&d, IWL_CSR_GP_CNTRL);
    if ((gp & (IWL_GP_CNTRL_MAC_CLOCK_READY |
               IWL_GP_CNTRL_INIT_DONE)) !=
        (IWL_GP_CNTRL_MAC_CLOCK_READY | IWL_GP_CNTRL_INIT_DONE)) {
        klog("IWL: APM not ready (GP_CNTRL=0x%08x); download skipped\n", gp);
        return;
    }

    n = iwl_fw_parse(bi, IWL_FW_TLV_SEC_INIT, &init);
    if (n <= 0) {
        klog("IWL: INIT image unavailable (%d); download skipped\n", n);
        return;
    }

    command = pci_config_read16(d.bus, d.dev, d.func, 0x04);
    if ((command & 0x0004u) == 0) {
        command |= 0x0004u;
        pci_config_write16(d.bus, d.dev, d.func, 0x04,
                           (unsigned short)command);
    }
    klog("IWL: PCI command=0x%04x (bus master enabled)\n",
         pci_config_read16(d.bus, d.dev, d.func, 0x04));
    klog("IWL: INIT %d section(s), GP_CNTRL=0x%08x\n", n, gp);

    /* The FH loader needs the FH Tx cause enabled; only this interrupt is
     * unmasked while the firmware image is being written. */
    iwl_write32(&d, IWL_CSR_INT, 0xFFFFFFFFu);
    iwl_write32(&d, IWL_CSR_INT_MASK, IWL_CSR_INT_BIT_FH_TX);
    iwl_write32(&d, IWL_CSR_FH_INT_STATUS, IWL_CSR_FH_INT_TX_MASK);
    klog("IWL: FH Tx interrupt enabled (CSR_INT_MASK=0x%08x)\n",
         iwl_read32(&d, IWL_CSR_INT_MASK));
    fw_save();

    rc = iwl_fw_load_init(&d, &init);
    if (rc != 0) {
        klog("IWL: INIT download FAILED rc=%d\n", rc);
        fw_save();
        return;
    }

    klog("IWL: INIT download complete; waiting for ALIVE is next\n");
    fw_save();
}
