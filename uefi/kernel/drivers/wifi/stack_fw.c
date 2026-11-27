/* Firmware loader glue: return the BootInfo WIFI9.UC blob synchronously. */
#include <linux/firmware.h>
#include <linux/slab.h>
#include <linux/device.h>
extern void klog(const char *fmt, ...);

extern const u8 *wifi_fw_blob;
extern unsigned int wifi_fw_blob_size;

int request_firmware_nowait(struct module *module, bool uevent,
                            const char *name, struct device *device,
                            gfp_t gfp, void *context,
                            void (*cont)(const struct firmware *fw,
                                         void *context))
{
    struct firmware *fw;
    (void)module; (void)uevent; (void)name; (void)device; (void)gfp;

    fw = kmalloc(sizeof(*fw), GFP_KERNEL);
    if (!fw)
        return -ENOMEM;
    fw->size = wifi_fw_blob_size;
    fw->data = wifi_fw_blob;
    fw->priv = NULL;
    klog("FW: request %s size %u\n", name, wifi_fw_blob_size);
    if (cont)
        cont(fw, context);
    return 0;
}

void release_firmware(const struct firmware *fw)
{
    kfree(fw);
}
