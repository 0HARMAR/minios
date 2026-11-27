/* Linux-typed platform functions used by the iwlwifi transport. */
#include <linux/types.h>
#include <linux/pci.h>
#include <linux/dma-mapping.h>
#include <linux/dmapool.h>
#include <linux/interrupt.h>
#include <linux/rfkill.h>
#include <linux/netdevice.h>
#include <linux/mm.h>
#include <linux/workqueue.h>
#include <linux/completion.h>
#include <linux/timer.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/firmware.h>
#include <linux/slab.h>
#include <linux/string.h>

extern void *dma_alloc(unsigned long size, unsigned long align,
                       unsigned long long *phys);
extern void dma_free(void *virt, unsigned long size);
extern unsigned int pci_config_read32(unsigned int b, unsigned int d,
                                      unsigned int f, unsigned int r);
extern unsigned short pci_config_read16(unsigned int b, unsigned int d,
                                        unsigned int f, unsigned int r);
extern void pci_config_write16(unsigned int b, unsigned int d, unsigned int f,
                               unsigned int r, unsigned short v);
extern int pci_find_cap(unsigned int b, unsigned int d, unsigned int f,
                        unsigned int cap);
extern void klog(const char *fmt, ...);
extern const u8 *wifi_fw_blob;
extern unsigned int wifi_fw_blob_size;

static unsigned int pb(const struct pci_dev *p) { return p->bus ? p->bus->number : 0; }
static unsigned int pd(const struct pci_dev *p) { return (p->devfn >> 3) & 0x1f; }
static unsigned int pf(const struct pci_dev *p) { return p->devfn & 7; }

int pci_read_config_dword(const struct pci_dev *p, int r, u32 *v)
{ *v = pci_config_read32(pb(p), pd(p), pf(p), (unsigned)r); return 0; }
int pci_read_config_word(const struct pci_dev *p, int r, u16 *v)
{ *v = pci_config_read16(pb(p), pd(p), pf(p), (unsigned)r); return 0; }
int pci_write_config_word(const struct pci_dev *p, int r, u16 v)
{ pci_config_write16(pb(p), pd(p), pf(p), (unsigned)r, v); return 0; }
int pci_write_config_byte(const struct pci_dev *p, int r, u8 v)
{
    u16 old = pci_config_read16(pb(p), pd(p), pf(p), (unsigned)r & ~1u);
    unsigned sh = ((unsigned)r & 1u) * 8;
    old = (u16)((old & ~(0xffu << sh)) | ((u16)v << sh));
    pci_config_write16(pb(p), pd(p), pf(p), (unsigned)r & ~1u, old);
    return 0;
}
int pcie_capability_read_word(struct pci_dev *p, int r, u16 *v)
{
    int cap = pci_find_cap(pb(p), pd(p), pf(p), 0x10);
    if (cap < 0x40) { *v = 0; return -1; }
    *v = pci_config_read16(pb(p), pd(p), pf(p), (unsigned)(cap + r));
    return 0;
}
int pci_enable_device(struct pci_dev *p) { (void)p; return 0; }
int pci_enable_msi(struct pci_dev *p) { (void)p; return -ENOSPC; }
int pci_enable_msix_range(struct pci_dev *p, struct msix_entry *e, int a, int b)
{ (void)p; (void)e; (void)a; (void)b; return -ENOSPC; }
int pci_disable_link_state(struct pci_dev *p, int s) { (void)p; (void)s; return 0; }
bool pci_pme_capable(struct pci_dev *p, pci_power_t s) { (void)p; (void)s; return false; }
int pci_reset_function(struct pci_dev *p) { (void)p; return 0; }
u16 pci_find_ext_capability(struct pci_dev *p, int c) { (void)p; (void)c; return 0; }
void pci_stop_and_remove_bus_device(struct pci_dev *p) { (void)p; }
unsigned int pci_rescan_bus(struct pci_bus *b) { (void)b; return 0; }
void pci_lock_rescan_remove(void) {}
void pci_unlock_rescan_remove(void) {}
struct pci_dev *pci_dev_get(struct pci_dev *p) { return p; }
void pci_dev_put(struct pci_dev *p) { (void)p; }
struct pci_dev *pci_get_device(unsigned int v, unsigned int d, struct pci_dev *f)
{ (void)v; (void)d; (void)f; return NULL; }
struct pci_dev *pci_get_slot(struct pci_bus *b, unsigned int d)
{ (void)b; (void)d; return NULL; }
const struct pci_device_id *pci_match_id(const struct pci_device_id *i,
                                         struct pci_dev *p)
{ (void)i; (void)p; return NULL; }

void *dma_alloc_attrs(struct device *dev, size_t size, dma_addr_t *h,
                      gfp_t flag, unsigned long attrs)
{
    unsigned long long pa = 0; void *p;
    (void)dev; (void)flag; (void)attrs;
    p = dma_alloc((unsigned long)size, 4096, &pa);
    if (p) memset(p, 0, size);
    if (h) *h = (dma_addr_t)pa;
    return p;
}
void dma_free_attrs(struct device *dev, size_t size, void *v, dma_addr_t h,
                    unsigned long attrs)
{ (void)dev; (void)size; (void)h; (void)attrs; dma_free(v, (unsigned long)size); }
dma_addr_t dma_map_page_attrs(struct device *dev, struct page *page,
                              size_t off, size_t size, enum dma_data_direction dir,
                              unsigned long attrs)
{ (void)dev; (void)size; (void)dir; (void)attrs; return (dma_addr_t)page_to_phys(page) + off; }
void dma_unmap_page_attrs(struct device *dev, dma_addr_t a, size_t s,
                          enum dma_data_direction d, unsigned long at)
{ (void)dev; (void)a; (void)s; (void)d; (void)at; }
int dma_map_sgtable(struct device *dev, struct sg_table *s,
                    enum dma_data_direction d, unsigned long a)
{ (void)dev; (void)s; (void)d; (void)a; return 0; }
void dma_unmap_sg_attrs(struct device *dev, struct scatterlist *s, int n,
                        enum dma_data_direction d, unsigned long a)
{ (void)dev; (void)s; (void)n; (void)d; (void)a; }
int dma_set_mask(struct device *d, u64 m) { (void)d; (void)m; return 0; }
int dma_set_coherent_mask(struct device *d, u64 m) { (void)d; (void)m; return 0; }

struct dma_pool *dma_pool_create_node(const char *n, struct device *d, size_t s,
                                      size_t a, size_t b, int node)
{ (void)n; (void)d; (void)s; (void)a; (void)b; (void)node; return (struct dma_pool *)1; }
void dma_pool_destroy(struct dma_pool *p) { (void)p; }
void dmam_pool_destroy(struct dma_pool *p) { (void)p; }
void *dma_pool_alloc(struct dma_pool *p, gfp_t f, dma_addr_t *h)
{ unsigned long long pa = 0; void *v; (void)p; (void)f; v = dma_alloc(4096, 256, &pa); if (h) *h = pa; return v; }
void dma_pool_free(struct dma_pool *p, void *v, dma_addr_t a) { (void)p; (void)a; dma_free(v, 4096); }
struct dma_pool *dmam_pool_create(const char *n, struct device *d, size_t s,
                                  size_t a, size_t b)
{ return dma_pool_create_node(n, d, s, a, b, 0); }

struct net_device *alloc_netdev_mqs(int sz, const char *name, unsigned char n,
                                    void (*setup)(struct net_device *),
                                    unsigned int txqs, unsigned int rxqs)
{
    struct net_device *dev;
    (void)name; (void)txqs; (void)rxqs;
    dev = kzalloc(sizeof(*dev) + sz + NETDEV_ALIGN, GFP_KERNEL);
    if (dev && setup)
        setup(dev);
    return dev;
}
struct net_device *alloc_netdev_dummy(int sz)
{ return alloc_netdev_mqs((int)sz, "dummy", 0, NULL, 1, 1); }
void free_netdev(struct net_device *n) { kfree(n); }
void netif_napi_add_weight_locked(struct net_device *d, struct napi_struct *n,
                                  int (*poll)(struct napi_struct *, int), int weight)
{ n->dev = d; n->poll = poll; n->weight = weight; }
void __napi_schedule(struct napi_struct *n)
{ if (n && n->poll) n->poll(n, n->weight); }
bool napi_schedule_prep(struct napi_struct *n) { (void)n; return true; }
bool napi_complete_done(struct napi_struct *n, int w) { (void)n; (void)w; }
void netif_carrier_on(struct net_device *d) { (void)d; }
void netif_carrier_off(struct net_device *d) { (void)d; }
int netif_receive_skb(struct sk_buff *s) { (void)s; return 0; }
void netif_receive_skb_list(struct list_head *l) { (void)l; }
int netif_rx(struct sk_buff *s) { (void)s; return 0; }

void complete(struct completion *c) { (void)c; }
void wait_for_completion(struct completion *c) { (void)c; }
void mutex_lock(struct mutex *m) { (void)m; }
void mutex_unlock(struct mutex *m) { (void)m; }
void msleep(unsigned int m) { extern void delay_ms(unsigned int); delay_ms(m); }
void usleep_range_state(unsigned long a, unsigned long b, unsigned int s)
{ extern void delay_ms(unsigned int); (void)b; (void)s; delay_ms((unsigned int)((a + 999) / 1000)); }

int devm_request_threaded_irq(struct device *d, unsigned int i,
                              irq_handler_t h, irq_handler_t t,
                              unsigned long f, const char *n, void *c)
{ (void)d; (void)i; (void)h; (void)t; (void)f; (void)n; (void)c; return 0; }

int request_firmware(const struct firmware **fw, const char *name,
                     struct device *dev)
{
    struct firmware *f;
    (void)name; (void)dev;
    f = kmalloc(sizeof(*f), GFP_KERNEL);
    if (!f) return -ENOMEM;
    f->size = wifi_fw_blob_size;
    f->data = wifi_fw_blob;
    f->priv = NULL;
    *fw = f;
    return 0;
}

void *pcpu_alloc_noprof(size_t size, size_t align, bool reserved, gfp_t gfp)
{
    void *p;
    (void)align; (void)reserved;
    p = kzalloc(size, gfp);
    klog("PCPU: s=%lu r=%lx\n", (unsigned long)size, (unsigned long)p);
    return p;
}
void free_percpu(void *p) { kfree(p); }

void *devm_kmalloc(struct device *dev, size_t size, gfp_t gfp)
{
    (void)dev;
    return __kmalloc_noprof(size, gfp);
}
char *devm_kasprintf(struct device *dev, gfp_t gfp, const char *fmt, ...)
{
    (void)dev; (void)gfp; (void)fmt;
    return NULL;
}
void *kmem_cache_alloc_noprof(struct kmem_cache *c, gfp_t f)
{
    (void)c;
    return __kmalloc_noprof(64, f);
}

struct kmem_cache *__kmem_cache_create_args(const char *name,
                                            unsigned int object_size,
                                            struct kmem_cache_args *args,
                                            slab_flags_t flags)
{
    (void)name; (void)object_size; (void)args; (void)flags;
    return (struct kmem_cache *)1;
}

struct rfkill *rfkill_alloc(const char *name, struct device *parent,
                            enum rfkill_type type, const struct rfkill_ops *ops,
                            void *data)
{
    (void)name; (void)parent; (void)type; (void)ops; (void)data;
    return (struct rfkill *)1;
}
void rfkill_destroy(struct rfkill *r) { (void)r; }
int rfkill_register(struct rfkill *r) { (void)r; return 0; }
void rfkill_unregister(struct rfkill *r) { (void)r; }


/* Page allocator backed by one contiguous identity-mapped DMA region. */
#define WIFI_PAGE_POOL 2048
static struct page wifi_pages[WIFI_PAGE_POOL];
static unsigned int wifi_page_next;
static unsigned long wifi_pool_pa;
static int wifi_pages_ready;

unsigned long vmemmap_base;

struct page *alloc_pages_noprof(gfp_t gfp, unsigned int order)
{
    unsigned int n = 1u << order;
    unsigned long long pa = 0;
    void *v;

    (void)gfp;
    if (!wifi_pages_ready) {
        v = dma_alloc(WIFI_PAGE_POOL * 4096, 4096, &pa);
        if (!v)
            return NULL;
        memset(v, 0, WIFI_PAGE_POOL * 4096);
        wifi_pool_pa = (unsigned long)pa;
        vmemmap_base = (unsigned long)(wifi_pages - (pa >> PAGE_SHIFT));
        wifi_pages_ready = 1;
    }
    if (wifi_page_next + n > WIFI_PAGE_POOL)
        return NULL;
    {
        struct page *p = &wifi_pages[wifi_page_next];
        wifi_page_next += n;
        return p;
    }
}

void __free_pages(struct page *page, unsigned int order) { (void)page; (void)order; }
void free_pages(unsigned long addr, unsigned int order) { (void)addr; (void)order; }

/*
 * PCI glue used by the outer driver probe (pcie/drv.c).  We never run that
 * probe - we call iwl_pci_gen1_2_probe() directly - but drv.c is linked for
 * iwl_pci_find_dev_info() and the device table, so its references must
 * resolve.
 */
void pci_set_master(struct pci_dev *p)
{
    u16 cmd = 0;

    if (!p)
        return;
    pci_read_config_word(p, PCI_COMMAND, &cmd);
    cmd |= PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER;
    pci_write_config_word(p, PCI_COMMAND, cmd);
}

int pcim_request_all_regions(struct pci_dev *p, const char *name)
{ (void)p; (void)name; return 0; }

void __iomem *pcim_iomap(struct pci_dev *p, int bar, unsigned long maxlen)
{ (void)p; (void)bar; (void)maxlen; return (void __iomem *)0; }

int pci_assign_resource(struct pci_dev *p, int bar)
{ (void)p; (void)bar; return 0; }

int __pci_register_driver(struct pci_driver *d, struct module *m,
                          const char *mod_name)
{ (void)d; (void)m; (void)mod_name; return 0; }

void pci_unregister_driver(struct pci_driver *d) { (void)d; }

int pcim_enable_device(struct pci_dev *p) { (void)p; return 0; }
