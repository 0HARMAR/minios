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
#include <net/net_namespace.h>
#include <linux/utsname.h>
#include <linux/etherdevice.h>
#include <linux/if_arp.h>
#include <linux/time.h>
#include <linux/stdarg.h>
#include <linux/efi.h>
#include <linux/acpi.h>
#include "iwl-csr.h"
#include "iwl-io.h"

/*
 * Data symbols the vendored stack references.  A weak *function* stub satisfies
 * the name at link time, but every load from such a symbol then reads the
 * stub's own opcode bytes - the bug that killed the RX path when
 * page_offset_base was still a stub.  These must be real objects.
 *
 * The port is single-netns, single-CPU and identity mapped, so the offsets are
 * zero; the point is that the storage is real and zeroed rather than code.
 */
struct net init_net;
struct uts_namespace init_uts_ns;
kmem_buckets kmalloc_caches[NR_KMALLOC_TYPES];
unsigned long phys_base;
unsigned long this_cpu_off;
const char shipped_regdb_certs[1];
/*
 * Time, randomness and netdev helpers that were still weak stubs returning 0.
 * Their Linux semantics are what the stack relies on: ktime is nanoseconds
 * since boot, get_random_bytes must actually fill the buffer, ether_setup must
 * initialise the Ethernet part of the netdev and dev_addr_mod must update the
 * interface address.
 */
extern unsigned long minios_jiffies(void);

/*
 * schedule() was a weak stub returning immediately: every wait_event() loop
 * then spun without ever servicing the device, so a wait whose condition
 * depends on a firmware reply could never make progress (and jiffies never
 * advanced either).  One "schedule" here means one polling step, the same
 * contract schedule_timeout() already implements.
 */
extern void minios_poll(void);

void schedule(void)
{
	minios_poll();
}

/*
 * Wait-queue plumbing.  There is one execution context, so nobody ever wakes
 * anybody: the entry is never linked into a list and prepare_to_wait_event()
 * reports "no signal pending".  wait_event() then degenerates into the polling
 * loop that schedule() above implements.  These still need real storage so a
 * caller that initialises a wait-queue head or an entry does not leave the
 * object uninitialised (the old stubs returned a value but did nothing).
 */
void __init_swait_queue_head(struct swait_queue_head *q, const char *name,
			     struct lock_class_key *key)
{
	(void)name;
	(void)key;
	/*
	 * Do NOT call init_swait_queue_head() here: that macro expands to a call
	 * to this very function, so it recursed until the stack overflowed (the
	 * boot stopped right after "Detected Intel(R) Wireless-AC 9560").
	 */
	memset(&q->lock, 0, sizeof(q->lock));
	q->task_list.next = &q->task_list;
	q->task_list.prev = &q->task_list;
}

void init_wait_entry(struct wait_queue_entry *wq_entry, int flags)
{
	wq_entry->flags = flags;
	wq_entry->private = (void *)0;
	wq_entry->func = (void *)0;
	INIT_LIST_HEAD(&wq_entry->entry);
}

long prepare_to_wait_event(struct wait_queue_head *q,
			   struct wait_queue_entry *wq_entry, int state)
{
	(void)q;
	(void)wq_entry;
	(void)state;
	return 0;
}

void finish_wait(struct wait_queue_head *q, struct wait_queue_entry *wq_entry)
{
	(void)q;
	(void)wq_entry;
}

size_t strnlen(const char *s, size_t count)
{
	size_t i;

	for (i = 0; i < count && s[i]; i++)
		;
	return i;
}

void netdev_rss_key_fill(void *buffer, size_t len)
{
	get_random_bytes(buffer, len);
}

/*
 * Name allocation for netdevs.  mac80211 passes the template ("wlan%d"); the
 * stub returned success without touching dev->name, leaving the template in
 * place.
 */
int dev_alloc_name(struct net_device *dev, const char *name)
{
	static unsigned int idx;
	char buf[IFNAMSIZ];
	const char *p, *q;
	unsigned int n, len = 0, i;
	char digits[12];
	unsigned int ndigits = 0;

	if (!dev || !name)
		return -EINVAL;

	/* find the "%d" placeholder */
	for (p = name; *p; p++)
		if (p[0] == '%' && p[1] == 'd')
			break;

	if (!*p) {
		for (i = 0; name[i] && i < IFNAMSIZ - 1; i++)
			dev->name[i] = name[i];
		dev->name[i] = 0;
		return 0;
	}

	n = idx++;
	do {
		digits[ndigits++] = '0' + (n % 10);
		n /= 10;
	} while (n);

	for (q = name; q < p; q++)
		buf[len++] = *q;
	for (i = 0; i < ndigits; i++)
		buf[len++] = digits[ndigits - 1 - i];
	for (q = p + 2; *q; q++)
		buf[len++] = *q;
	buf[len] = 0;

	for (i = 0; buf[i] && i < IFNAMSIZ - 1; i++)
		dev->name[i] = buf[i];
	dev->name[i] = 0;
	return 0;
}



ktime_t ktime_get(void)
{
	return (u64)minios_jiffies() * 1000000ULL;
}

ktime_t ktime_get_with_offset(enum tk_offsets offs)
{
	(void)offs;
	return ktime_get();
}

ktime_t ktime_get_coarse_with_offset(enum tk_offsets offs)
{
	(void)offs;
	return ktime_get();
}

time64_t ktime_get_seconds(void)
{
	return (u64)minios_jiffies() / 1000ULL;
}

void get_random_bytes(void *buf, size_t len)
{
	static u64 state;
	u8 *p = buf;
	size_t i;

	if (!state)
		state = 0x9e3779b97f4a7c15ULL ^ ((u64)minios_jiffies() << 17);

	for (i = 0; i < len; i++) {
		state ^= state << 13;
		state ^= state >> 7;
		state ^= state << 17;
		p[i] = (u8)(state >> 24);
	}
}

void ether_setup(struct net_device *dev)
{
	dev->type = ARPHRD_ETHER;
	dev->hard_header_len = ETH_HLEN;
	dev->min_header_len = ETH_HLEN;
	dev->mtu = ETH_DATA_LEN;
	dev->min_mtu = ETH_MIN_MTU;
	dev->max_mtu = ETH_DATA_LEN;
	dev->addr_len = ETH_ALEN;
	dev->tx_queue_len = 1000;
	dev->flags = IFF_BROADCAST | IFF_MULTICAST;
	dev->priv_flags |= IFF_TX_SKB_SHARING;
	eth_broadcast_addr(dev->broadcast);
}

void dev_addr_mod(struct net_device *dev, unsigned int offset,
		  const void *addr, size_t len)
{
	memcpy(dev->dev_addr + offset, addr, len);
}

size_t shipped_regdb_certs_len;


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
/*
 * Disable PCIe ASPM (L0s/L1) the way Linux's pci_disable_link_state() does at
 * probe time.  This was a no-op stub, so the 9560 kept entering low power link
 * states that the firmware bring-up and scan engine are sensitive to.
 *
 * ASPM is negotiated per link: clearing the ASPM enable bits in the endpoint's
 * Link Control register is enough to stop the link from entering L0s/L1.
 */
int pci_disable_link_state(struct pci_dev *p, int s)
{
    unsigned int b = pb(p), d = pd(p), f = pf(p);
    int cap;
    u16 lnk, lctl;

    cap = pci_find_cap(b, d, f, 0x10);       /* PCI_CAP_ID_EXP */
    if (cap < 0x40)
        return -ENOSYS;

    lnk = pci_config_read16(b, d, f, (unsigned int)cap + 0x10);  /* LNKCTL */
    lctl = lnk & ~0x3u;                       /* clear L0s + L1 enable */

    /*
     * Also clear Common Clock / Extended Sync / Clock PM?  No: only ASPM
     * control is the driver's business here.
     */
    if (lctl != lnk) {
        pci_config_write16(b, d, f, (unsigned int)cap + 0x10, lctl);
        klog("PCI: ASPM disabled on %02x:%02x.%u (LNKCTL 0x%04x -> 0x%04x)\n",
             b, d, f, lnk, lctl);
    } else {
        klog("PCI: ASPM already off on %02x:%02x.%u (LNKCTL 0x%04x)\n",
             b, d, f, lnk);
    }
    return 0;
}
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

/*
 * Netdevice notifier chain.  cfg80211's notifier is what sets
 * wdev->netdev during NETDEV_POST_INIT and cfg80211_init_wdev() with it;
 * with register_netdevice() stubbed out that assignment never happened and
 * every wdev kept a NULL netdev, so cfg80211_get_bss()/scan had no interface
 * to work on.  mac80211's only interest here is NETDEV_CHANGENAME.
 */
static struct notifier_block *g_netdev_notifiers;

static void netdev_notify(unsigned long val, struct net_device *dev)
{
    struct netdev_notifier_info info;
    struct notifier_block *nb;

    info.dev = dev;
    info.extack = (struct netlink_ext_ack *)0;
    for (nb = g_netdev_notifiers; nb != (struct notifier_block *)0;
         nb = nb->next) {
        if (nb->notifier_call)
            nb->notifier_call(nb, val, &info);
    }
}

int register_netdevice_notifier(struct notifier_block *nb)
{
    nb->next = g_netdev_notifiers;
    g_netdev_notifiers = nb;
    return 0;
}

int unregister_netdevice_notifier(struct notifier_block *nb)
{
    struct notifier_block **pp = &g_netdev_notifiers;

    while (*pp != (struct notifier_block *)0) {
        if (*pp == nb) {
            *pp = nb->next;
            return 0;
        }
        pp = &(*pp)->next;
    }
    return 0;
}

int register_netdevice(struct net_device *dev)
{
    netdev_notify(NETDEV_POST_INIT, dev);
    netdev_notify(NETDEV_REGISTER, dev);
    return 0;
}

/*
 * net/core/dev.c's dev_open().  Opening the interface is what makes mac80211
 * call drv_start() (iwl_mvm_start) and drv_add_interface(), and therefore what
 * sets IEEE80211_SDATA_IN_DRIVER; without it every drv_* op bails out with
 * -EIO and cfg80211_scan() fails.
 */
int dev_open(struct net_device *dev, struct netlink_ext_ack *extack)
{
    int ret;

    (void)extack;
    if (!dev || !dev->netdev_ops || !dev->netdev_ops->ndo_open)
        return -EINVAL;
    if (netif_running(dev))
        return 0;

    set_bit(__LINK_STATE_START, &dev->state);
    ret = dev->netdev_ops->ndo_open(dev);
    if (ret) {
        clear_bit(__LINK_STATE_START, &dev->state);
        return ret;
    }
    return 0;
}
void netif_napi_add_weight_locked(struct net_device *d, struct napi_struct *n,
                                  int (*poll)(struct napi_struct *, int), int weight)
{ n->dev = d; n->poll = poll; n->weight = weight; }
/*
 * NAPI without a softirq: run the poll inline, but never re-enter it.  Polling
 * inline while a poll is already running made iwl_pcie_rx_handle() recurse
 * (mac80211 can schedule NAPI again while processing a frame), and the nested
 * call corrupted the RX queue's read/write bookkeeping - the firmware then
 * wrote RBs the host had never handed it ("Invalid rxb from HW").
 */
static struct napi_struct *minios_napi_active;
static struct napi_struct *minios_napi_pending;

void __napi_schedule(struct napi_struct *n)
{
	if (!n || !n->poll)
		return;

	if (minios_napi_active) {
		minios_napi_pending = n;
		return;
	}

	minios_napi_active = n;
	for (;;) {
		struct napi_struct *cur = minios_napi_pending ? minios_napi_pending : n;

		minios_napi_pending = (struct napi_struct *)0;
		cur->poll(cur, cur->weight);
		if (!minios_napi_pending)
			break;
	}
	minios_napi_active = (struct napi_struct *)0;
}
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
/*
 * cfg80211/mac80211 assert that the RTNL is held around configuration
 * changes.  This kernel is single threaded and has no RTNL, but the invariant
 * those ASSERT_RTNL() checks describe does hold here: nothing else can run at
 * the same time.  A 0 makes every check warn.
 */
int rtnl_is_locked(void) { return 1; }
void msleep(unsigned int m) { extern void delay_ms(unsigned int); delay_ms(m); }
void usleep_range_state(unsigned long a, unsigned long b, unsigned int s)
{ extern void delay_ms(unsigned int); (void)b; (void)s; delay_ms((unsigned int)((a + 999) / 1000)); }

/* Handlers registered by the driver, driven from the poll loop. */
#define MINIOS_IRQ_MAX 16
static struct {
    int used;
    unsigned int irq;
    irq_handler_t hard;
    irq_handler_t thread;
    void *dev_id;
} g_irq[MINIOS_IRQ_MAX];

int devm_request_threaded_irq(struct device *d, unsigned int i,
                              irq_handler_t h, irq_handler_t t,
                              unsigned long f, const char *n, void *c)
{
    int k, slot = -1;

    (void)d; (void)f; (void)n;

    for (k = 0; k < MINIOS_IRQ_MAX; k++) {
        if (g_irq[k].used && g_irq[k].irq == i) {
            slot = k;
            break;
        }
        if (!g_irq[k].used && slot < 0)
            slot = k;
    }
    if (slot < 0)
        return -ENOMEM;

    g_irq[slot].used = 1;
    g_irq[slot].irq = i;
    g_irq[slot].hard = h;
    g_irq[slot].thread = t;
    g_irq[slot].dev_id = c;
    return 0;
}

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
extern unsigned long mini_vsnprintf(char *out, unsigned long cap,
                                    const char *fmt, va_list ap);

/*
 * Event-driven servicing, like Linux: only invoke the interrupt handler when
 * the device actually reports an unmasked cause.  Previously the port called
 * iwl_pcie_irq_handler() on every poll, which also re-wrote the interrupt
 * masks thousands of times per second when nothing was pending.
 */
extern struct iwl_trans *wifi_trans;

bool minios_device_irq_pending(void)
{
    u32 inta, mask;

    if (!wifi_trans)
        return false;

    inta = iwl_read32(wifi_trans, CSR_INT);
    if (!inta)
        return false;

    mask = iwl_read32(wifi_trans, CSR_INT_MASK);
    return mask == 0 || (inta & mask) != 0;
}

/*
 * EFI runtime services for the vendored iwlwifi UEFI table reader
 * (fw/uefi.c).  Backed by the firmware's GetVariable/SetVariable through the
 * mini-OS UEFI runtime glue.
 */
extern long minios_efi_get_variable(void *name, void *guid,
                                    unsigned int *attr, unsigned long *size,
                                    void *data);
extern long minios_efi_set_variable(void *name, void *guid, unsigned int attr,
                                    unsigned long size, void *data);

static efi_status_t port_efi_get_variable(efi_char16_t *name,
                                          efi_guid_t *guid, u32 *attr,
                                          unsigned long *size, void *data)
{
    return (efi_status_t)minios_efi_get_variable((void *)name, (void *)guid,
                                                 attr, size, data);
}

static efi_status_t port_efi_set_variable(efi_char16_t *name, efi_guid_t *guid,
                                          u32 attr, unsigned long size,
                                          void *data)
{
    return (efi_status_t)minios_efi_set_variable((void *)name, (void *)guid,
                                                 attr, size, data);
}

/*
 * ACPI _DSM tables (WGDS/WRDS/EWRD/PPAG): evaluating _DSM needs an AML
 * interpreter, which the mini-OS does not have.  Report "not supported"
 * explicitly instead of silently returning zero, so the driver and the log
 * agree that this platform information is unavailable.
 */
bool acpi_check_dsm(acpi_handle handle, const guid_t *guid, u64 rev, u64 funcs)
{
    static int logged;

    (void)handle;
    (void)guid;
    (void)rev;
    (void)funcs;

    if (!logged) {
        logged = 1;
        klog("ACPI: _DSM evaluation not supported (no AML interpreter)\n");
    }
    return false;
}

union acpi_object *acpi_evaluate_dsm(acpi_handle handle, const guid_t *guid,
                                     u64 rev, u64 func,
                                     union acpi_object *argv4)
{
    (void)handle;
    (void)guid;
    (void)rev;
    (void)func;
    (void)argv4;
    return (union acpi_object *)0;
}

bool is_acpi_device_node(const struct fwnode_handle *fwnode)
{
    (void)fwnode;
    return false;
}

struct efi efi = {
    .flags = EFI_RT_SUPPORTED_GET_VARIABLE | EFI_RT_SUPPORTED_SET_VARIABLE,
    .get_variable = port_efi_get_variable,
    .set_variable = port_efi_set_variable,
};

char *devm_kasprintf(struct device *dev, gfp_t gfp, const char *fmt, ...)
{
    va_list ap;
    char tmp[128];
    unsigned long n;
    char *buf;

    (void)dev;

    va_start(ap, fmt);
    n = mini_vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n >= sizeof(tmp))
        n = sizeof(tmp) - 1;

    buf = __kmalloc_noprof(n + 1, gfp);
    if (!buf)
        return (char *)0;
    memcpy(buf, tmp, n);
    buf[n] = 0;
    return buf;
}

/*
 * MSI-X: not enabled yet.  Handing the driver vector numbers without a way to
 * deliver those vectors makes iwl_mvm take the MSI-X path and then time out
 * waiting for the ALIVE notification ("Failed to start RT ucode: -110"), so
 * stay on the legacy single-queue path until the MSI-X table + handler
 * dispatch are implemented together.
 */
extern unsigned int apic_id(void);
extern volatile void *wifi_bar0;

#define MINIOS_MSIX_VECTOR_BASE 0x50u
#define MINIOS_MSIX_MAX 8

/*
 * MSI-X stays disabled: enabling it makes iwl_mvm take its MSI-X RX path,
 * whose per-queue handlers need the FH cause mask/ack machinery that the
 * poll-based port does not drive yet.  Without it the first host command after
 * firmware load times out ("Failed to run init config command: -110").
 * iwl_mvm then falls back to a single RX queue and skips
 * RFH_QUEUE_CONFIG_CMD/RSS_CONFIG_CMD - the one remaining difference from
 * Linux that we know about.
 */
int pci_enable_msix_range(struct pci_dev *p, struct msix_entry *e,
                          int minvec, int maxvec)
{
    (void)p; (void)e; (void)minvec; (void)maxvec;
    return -ENOSPC;
}

void minios_irq_dispatch(void)
{
    int i;

    for (i = 0; i < MINIOS_IRQ_MAX; i++) {
        if (!g_irq[i].used)
            continue;
        if (g_irq[i].thread)
            (void)g_irq[i].thread((int)g_irq[i].irq, g_irq[i].dev_id);
        else if (g_irq[i].hard)
            (void)g_irq[i].hard((int)g_irq[i].irq, g_irq[i].dev_id);
    }
}

int minios_irq_count(void)
{
    int i, n = 0;

    for (i = 0; i < MINIOS_IRQ_MAX; i++)
        if (g_irq[i].used)
            n++;
    return n;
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
static void *wifi_pool_va;
static unsigned int wifi_free_stack[WIFI_PAGE_POOL];
static unsigned int wifi_free_n;
static unsigned long wifi_pool_pa;
static int wifi_pages_ready;

unsigned long vmemmap_base;
/*
 * Linux's __va() adds this to a physical address.  It must be a real
 * variable: the linker otherwise resolves the name to one of the weak
 * function stubs in stack_stubs.c and page_address() happily adds that
 * function's first eight opcode bytes to the address.  The kernel identity
 * maps low RAM and dma_alloc() returns the physical address as the virtual
 * one, so the correct value is 0.
 */
unsigned long page_offset_base;

/*
 * Module-parameter descriptors referenced from the __param sections of the
 * vendored objects.  Nothing in this kernel walks those tables, so zeroed
 * descriptors are enough - but they have to be *data*: a function stub
 * satisfies the name at link time and leaves the __param relocation pointing
 * at glue code instead of an object.
 */
const struct kernel_param_ops param_ops_bool = { };
const struct kernel_param_ops param_ops_charp = { };
const struct kernel_param_ops param_ops_int = { };
const struct kernel_param_ops param_ops_uint = { };

/*
 * Page pool with reference counting, mirroring Linux's alloc_pages()/put_page()
 * model: a page goes back to the free list only when its last reference is
 * dropped (skb fragments hold one, iwlwifi's shared RX page holds one more).
 * Without the refcount, freeing the skb page and the driver's own release
 * would hand the same page out twice.
 */
struct page *alloc_pages_noprof(gfp_t gfp, unsigned int order)
{
    unsigned int n = 1u << order;
    unsigned long long pa = 0;
    void *v;

    (void)gfp;
    if (!wifi_pages_ready) {
        unsigned int i;

        v = dma_alloc(WIFI_PAGE_POOL * 4096, 4096, &pa);
        if (!v)
            return NULL;
        memset(v, 0, WIFI_PAGE_POOL * 4096);
        wifi_pool_va = v;
        wifi_pool_pa = (unsigned long)pa;
        vmemmap_base = (unsigned long)(wifi_pages - (pa >> PAGE_SHIFT));
        for (i = 0; i < WIFI_PAGE_POOL; i++)
            atomic_set(&wifi_pages[i]._refcount, 0);
        wifi_pages_ready = 1;
    }

    if (order == 0 && wifi_free_n > 0) {
        struct page *p = &wifi_pages[wifi_free_stack[--wifi_free_n]];

        atomic_set(&p->_refcount, 1);
        memset((unsigned char *)wifi_pool_va +
               (unsigned long)(p - wifi_pages) * 4096, 0, 4096);
        return p;
    }

    if (wifi_page_next + n > WIFI_PAGE_POOL)
        return NULL;
    {
        struct page *p = &wifi_pages[wifi_page_next];
        wifi_page_next += n;
        atomic_set(&p->_refcount, 1);
        return p;
    }
}

static void wifi_free_page_to_pool(struct page *page)
{
    unsigned int idx = (unsigned int)(page - wifi_pages);

    if (idx >= WIFI_PAGE_POOL)
        return;
    if (wifi_free_n < WIFI_PAGE_POOL)
        wifi_free_stack[wifi_free_n++] = idx;
}

/*
 * Linux semantics: __free_pages() drops one reference and only returns the
 * page to the allocator when the count reaches zero.  Freeing unconditionally
 * recycled pages that iwlwifi still shares (iwl_pcie_rx_alloc_page() takes an
 * extra reference for the shared receive page), which corrupted the device
 * start-up and made the INIT ucode load fail with -EIO.
 */
void __free_pages(struct page *page, unsigned int order)
{
    if (!page || !wifi_pages_ready || order != 0)
        return;

    if (atomic_dec_and_test(&page->_refcount))
        wifi_free_page_to_pool(page);
}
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
