#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
typedef uint16_t __le16; typedef uint32_t __le32; typedef uint64_t __le64;
typedef uint16_t __be16; typedef uint32_t __be32; typedef uint64_t __be64;
typedef unsigned long dma_addr_t;
typedef unsigned int gfp_t;
typedef unsigned long netdev_features_t;
typedef uint8_t __u8; typedef uint16_t __u16; typedef uint32_t __u32; typedef uint64_t __u64;
typedef int8_t __s8; typedef int16_t __s16; typedef int32_t __s32; typedef int64_t __s64;
typedef unsigned int fmode_t;
typedef int irqreturn_t;
typedef struct { int counter; } atomic_t;
typedef struct { long counter; } atomic64_t;
typedef struct { int lock; } spinlock_t;
typedef struct { int lock; } raw_spinlock_t;
typedef struct { int lock; } mutex_t;
struct mutex { int lock; };
struct completion { int done; };
typedef struct { int dummy; } wait_queue_head_t;
typedef struct { int dummy; } wait_queue_entry_t;
struct list_head { struct list_head *next, *prev; };
struct hlist_head { struct hlist_node *first; };
struct hlist_node { struct hlist_node *next, **pprev; };
struct timer_list { void (*function)(struct timer_list *); unsigned long expires; unsigned long data; };
struct work_struct { void (*func)(struct work_struct *); unsigned long data; };
struct delayed_work { struct work_struct work; };
struct kobject { int dummy; };
struct device { void *drvdata; const char *name; struct kobject kobj; };
struct pci_dev { struct device dev; struct pci_bus *bus; unsigned int vendor, device, subsystem_vendor, subsystem_device; unsigned int devfn; int irq; };
struct dentry { int dummy; };
struct file { int dummy; };
struct seq_file { char *buf; size_t size; size_t count; };
struct sk_buff_head { struct sk_buff *next, *prev; unsigned int qlen; };
struct sk_buff { unsigned char cb[48]; unsigned int len, data_len; unsigned char *data; unsigned char *head, *tail, *end; unsigned int truesize; };
struct napi_struct { struct net_device *dev; int (*poll)(struct napi_struct *, int); int weight; };
struct net_device { int dummy; };
struct firmware { size_t size; const u8 *data; };
struct page { int dummy; };
struct scatterlist { unsigned long page_link; unsigned int offset, length; dma_addr_t dma_address; };
struct sg_table { struct scatterlist *sgl; unsigned int nents, orig_nents; };
struct dma_pool { int dummy; };
typedef struct { int dummy; } rwlock_t;
typedef struct { int refs; } refcount_t;
typedef struct { unsigned long bits[1]; } cpumask_t;
struct msix_entry { u16 vector; u16 entry; };
struct workqueue_struct;
extern struct workqueue_struct *system_unbound_wq;

#define IS_ENABLED(x) 0
#define IS_BUILTIN(x) 0
#define IS_MODULE(x) 0
#define IS_REACHABLE(x) 0
#define DECLARE_BITMAP(name,bits) unsigned long name[BITS_TO_LONGS(bits)]
#define BIT(n) (1UL << (n))
#define BIT_ULL(n) (1ULL << (n))
#define GENMASK(h,l) (((~0UL) << (l)) & (~0UL >> (sizeof(unsigned long)*8 - 1 - (h))))
#define GENMASK_ULL(h,l) (((~0ULL) << (l)) & (~0ULL >> (64 - 1 - (h))))
#define FIELD_PREP(m,v) (((v) << __builtin_ctzl(m)) & (m))
#define FIELD_GET(m,v) (((v) & (m)) >> __builtin_ctzl(m))
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
#define DECLARE_FLEX_ARRAY(type, name) \
    struct { struct { } __empty_ ## name; type name[]; }
#define offsetofend(type, member) (offsetof(type, member) + sizeof(((type *)0)->member))
#define container_of(p,t,m) ((t *)((char *)(p) - offsetof(t,m)))
#define DIV_ROUND_UP(n,d) (((n)+(d)-1)/(d))
#define DIV_ROUND_CLOSEST(n,d) (((n)+(d)/2)/(d))
#define ALIGN(x,a) (((x)+(a)-1)&~((a)-1))
#define roundup(x,y) ALIGN(x,y)
#define rounddown(x,y) ((x) & ~((y)-1))
#define min(a,b) ((a)<(b)?(a):(b))
#define max(a,b) ((a)>(b)?(a):(b))
#define min_t(t,a,b) ((t)(a)<(t)(b)?(t)(a):(t)(b))
#define max_t(t,a,b) ((t)(a)>(t)(b)?(t)(a):(t)(b))
#define clamp(v,lo,hi) min(max(v,lo),hi)
#define clamp_t(t,v,lo,hi) min_t(t,max_t(t,v,lo),hi)
#define likely(x) __builtin_expect(!!(x),1)
#define unlikely(x) __builtin_expect(!!(x),0)
#define __packed __attribute__((packed))
#define __printf(a,b) __attribute__((format(printf,a,b)))
#define __scanf(a,b) __attribute__((format(scanf,a,b)))
#define fallthrough __attribute__((fallthrough))
#define __aligned(x) __attribute__((aligned(x)))
#define __maybe_unused __attribute__((unused))
#define __must_check __attribute__((warn_unused_result))
#define __iomem
#define __percpu
#define __user
#define __force
#define __bitwise
#define __bitwise__
#define __cond_lock(x,c) (c)
#define __releases(x)
#define __acquires(x)
#define __must_hold(x)
#define __rcu
#define __init
#define __exit
#define __read_mostly
#define noinline __attribute__((noinline))
#define barrier() __asm__ __volatile__("": : :"memory")
#define smp_mb() barrier()
#define smp_rmb() barrier()
#define smp_wmb() barrier()
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x,v) ((x)=(v))
#define ACCESS_ONCE(x) (x)
#define BITS_PER_LONG (sizeof(unsigned long)*8)
#define BITS_PER_BYTE 8
#define PAGE_SHIFT 12
#define PAGE_MASK (~(PAGE_SIZE-1))
extern unsigned long jiffies;
#define USEC_PER_MSEC 1000UL
#define MSEC_PER_SEC 1000UL
#define msecs_to_jiffies(x) ((x)*(HZ/1000))
#define HZ 1000
#define PAGE_SIZE (1UL<<PAGE_SHIFT)
#define BITS_TO_LONGS(n) DIV_ROUND_UP(n,BITS_PER_LONG)
#define ilog2(n) (31 - __builtin_clz((unsigned int)(n)))
#define fls(n) (32 - __builtin_clz((unsigned int)(n)))
#define ffs(n) __builtin_ffs((int)(n))
#define lower_32_bits(n) ((u32)(n))
#define upper_32_bits(n) ((u32)(((n)>>16)>>16))
#define cpu_to_le16(x) ((__le16)(x))
#define cpu_to_le32(x) ((__le32)(x))
#define cpu_to_le64(x) ((__le64)(x))
#define le16_to_cpu(x) ((u16)(x))
#define le32_to_cpu(x) ((u32)(x))
#define le64_to_cpu(x) ((u64)(x))
#define cpu_to_be16(x) ((__be16)(x))
#define cpu_to_be32(x) ((__be32)(x))
#define be16_to_cpu(x) ((u16)(x))
#define be32_to_cpu(x) ((u32)(x))
#define le16_add_cpu(p,v) (*(p) = cpu_to_le16((u16)(le16_to_cpu(*(p)) + (v))))
#define le32_add_cpu(p,v) (*(p) = cpu_to_le32(le32_to_cpu(*(p)) + (v)))
#define sizeof_field(t,m) sizeof(((t *)0)->m)
#define struct_size(p,m,n) (sizeof(*(p)) + sizeof((p)->m[0])*(n))
#define flex_array_size(p,m,n) (sizeof((p)->m[0])*(n))
#define ETH_ALEN 6
#define DMI_SYS_VENDOR 0
#define DMI_PRODUCT_NAME 1
#define DMI_BOARD_NAME 2
#define DMI_BIOS_VERSION 3
#define DMI_BIOS_DATE 4
#define ETH_HLEN 14
#define ETH_P_IP 0x0800
#define ETH_P_IPV6 0x86DD
#define IEEE80211_MAX_SSID_LEN 32
#define IEEE80211_NUM_ACS 4
enum nl80211_band { NL80211_BAND_2GHZ, NL80211_BAND_5GHZ, NL80211_BAND_6GHZ, NUM_NL80211_BANDS };
struct ieee80211_hdr { __le16 frame_control; __le16 duration_id; u8 addr1[6]; u8 addr2[6]; u8 addr3[6]; __le16 seq_ctrl; } __packed;
struct ieee80211_sband_iftype_data { int dummy; };
struct ieee80211_channel { int hw_value; int center_freq; int band; unsigned int flags; };
struct ieee80211_supported_band { struct ieee80211_channel *channels; int n_channels; int band; };
struct ieee80211_sta { int dummy; };
struct wireless_dev { struct net_device *netdev; int iftype; };
typedef struct { u8 b[16]; } guid_t;
#define GUID_INIT(a,b,c,d0,d1,d2,d3,d4,d5,d6,d7) {{0}}
#define DMA_ATTR_SKIP_CPU_SYNC 0
struct ieee80211_tx_info { int dummy; };
#define IEEE80211_SKB_CB(skb) ((struct ieee80211_tx_info *)(skb)->cb)
struct { int dummy; } __attribute__((unused));
struct dmi_strmatch { int slot; const char *substr; };
struct dmi_system_id { const char *ident; struct dmi_strmatch matches[4]; int dummy; };
#define DMI_MATCH(a,b) { (a), (b) }
#define DMI_EXACT_MATCH(a,b) { (a), (b) }
static inline int dmi_check_system(const struct dmi_system_id *d){(void)d; return 0;}
static inline const char *dmi_get_system_info(int f){(void)f; return NULL;}
enum nl80211_iftype {
 NL80211_IFTYPE_UNSPECIFIED, NL80211_IFTYPE_ADHOC, NL80211_IFTYPE_STATION,
 NL80211_IFTYPE_AP, NL80211_IFTYPE_AP_VLAN, NL80211_IFTYPE_WDS,
 NL80211_IFTYPE_MONITOR, NL80211_IFTYPE_MESH_POINT, NL80211_IFTYPE_P2P_CLIENT,
 NL80211_IFTYPE_P2P_GO, NL80211_IFTYPE_P2P_DEVICE, NL80211_IFTYPE_OCB,
 NL80211_IFTYPE_NAN, NUM_NL80211_IFTYPES
};
#define TRUE 1
#define FALSE 0

static inline u16 get_unaligned_le16(const void *p){u16 v; __builtin_memcpy(&v,p,2); return v;}
static inline u32 get_unaligned_le32(const void *p){u32 v; __builtin_memcpy(&v,p,4); return v;}
static inline void put_unaligned_le16(u16 v, void *p){__builtin_memcpy(p,&v,2);}
static inline void put_unaligned_le32(u32 v, void *p){__builtin_memcpy(p,&v,4);}
static inline u32 le32_get_bits(__le32 v, u32 m){return (le32_to_cpu(v)&m)>>__builtin_ctzl(m);}
static inline u16 le16_get_bits(__le16 v, u16 m){return (le16_to_cpu(v)&m)>>__builtin_ctz(m);}

static inline void *kmalloc(size_t n, gfp_t f){(void)f; return malloc(n);}
static inline void *kzalloc(size_t n, gfp_t f){(void)f; return calloc(1,n);}
static inline void kfree(const void *p){free((void *)p);}
static inline void kfree_sensitive(const void *p){free((void *)p);}
static inline void *vmalloc(size_t n){return malloc(n);}
static inline void vfree(const void *p){free((void *)p);}
static inline void *dma_alloc_coherent(struct device *d, size_t n, dma_addr_t *a, gfp_t f){(void)d;(void)f; void *p=calloc(1,n); if(a)*a=(dma_addr_t)p; return p;}
static inline void dma_free_coherent(struct device *d, size_t n, void *v, dma_addr_t a){(void)d;(void)n;(void)a; free(v);}
static inline dma_addr_t dma_map_single(struct device *d, void *p, size_t n, int dir){(void)d;(void)n;(void)dir; return (dma_addr_t)p;}
static inline void dma_unmap_single(struct device *d, dma_addr_t a, size_t n, int dir){(void)d;(void)a;(void)n;(void)dir;}
static inline int dma_mapping_error(struct device *d, dma_addr_t a){(void)d; return a==0;}
static inline void spin_lock_bh(spinlock_t *l){(void)l;}
static inline void spin_unlock_bh(spinlock_t *l){(void)l;}
static inline void spin_lock(spinlock_t *l){(void)l;}
static inline void spin_unlock(spinlock_t *l){(void)l;}
static inline void spin_lock_irqsave(spinlock_t *l, unsigned long f){(void)l;(void)f;}
static inline void spin_unlock_irqrestore(spinlock_t *l, unsigned long f){(void)l;(void)f;}
static inline void spin_lock_init(spinlock_t *l){(void)l;}
static inline void mutex_init(struct mutex *m){(void)m;}
static inline void mutex_lock(struct mutex *m){(void)m;}
static inline void mutex_unlock(struct mutex *m){(void)m;}
static inline void init_waitqueue_head(wait_queue_head_t *w){(void)w;}
static inline void init_completion(struct completion *c){(void)c;}
static inline void complete(struct completion *c){(void)c;}
static inline void schedule_work(struct work_struct *w){(void)w;}
static inline bool queue_work(int wq, struct work_struct *w){(void)wq;(void)w; return true;}
static inline void flush_work(struct work_struct *w){(void)w;}
static inline void cancel_work_sync(struct work_struct *w){(void)w;}
static inline void timer_setup(struct timer_list *t, void (*f)(struct timer_list *), unsigned int fl){(void)fl;t->function=f;}
static inline void mod_timer(struct timer_list *t, unsigned long e){t->expires=e;}
static inline int del_timer_sync(struct timer_list *t){(void)t; return 0;}
static inline bool napi_schedule(struct napi_struct *n){(void)n; return true;}
static inline bool napi_schedule_prep(struct napi_struct *n){(void)n; return true;}
static inline void napi_enable(struct napi_struct *n){(void)n;}
static inline void napi_disable(struct napi_struct *n){(void)n;}
static inline void napi_complete_done(struct napi_struct *n, int w){(void)n;(void)w;}
#define netif_napi_add(...) do {} while (0)
static inline struct dentry *debugfs_create_dir(const char *n, struct dentry *p){(void)n;(void)p; return NULL;}
static inline struct dentry *debugfs_create_file(const char *n, unsigned short m, struct dentry *p, void *d, const void *f){(void)n;(void)m;(void)p;(void)d;(void)f; return NULL;}
static inline void debugfs_remove_recursive(struct dentry *d){(void)d;}
static inline int seq_printf(struct seq_file *s, const char *f, ...){(void)s;(void)f; return 0;}

#define WARN_ON(x) (!!(x))
#define WARN_ON_ONCE(x) (!!(x))
#define WARN(x,f,...) (!!(x))
#define BUG_ON(x) do { if (x) __builtin_trap(); } while (0)
#define BUILD_BUG_ON(x) ((void)0)
#define might_sleep() do {} while (0)
#define lockdep_assert_held(x) do {} while (0)
#define rcu_read_lock() do {} while (0)
#define rcu_read_unlock() do {} while (0)
#define rcu_dereference(p) (p)
#define rcu_assign_pointer(p,v) ((p)=(v))
#define synchronize_rcu() do {} while (0)
#define EXPORT_SYMBOL(x)
#define EXPORT_SYMBOL_GPL(x)
#define MODULE_LICENSE(x)
#define MODULE_AUTHOR(x)
#define MODULE_DESCRIPTION(x)
#define MODULE_FIRMWARE(x)
#define module_param(a,b,c)
#define module_param_named(a,b,c,d)
#define MODULE_PARM_DESC(a,b)
#define MODULE_DEVICE_TABLE(a,b)
#define module_init(x)
#define module_exit(x)
#define pr_err(f,...) do {} while (0)
#define pr_info(f,...) do {} while (0)
#define pr_debug(f,...) do {} while (0)
#define dev_err(d,f,...) do {} while (0)
#define dev_info(d,f,...) do {} while (0)
#define dev_dbg(d,f,...) do {} while (0)
#define dev_warn(d,f,...) do {} while (0)
#define pci_err(d,f,...) do {} while (0)
#define pci_info(d,f,...) do {} while (0)
#define pci_name(d) "pci"
#define pci_get_drvdata(d) ((d)->dev.drvdata)
#define pci_set_drvdata(d,v) ((d)->dev.drvdata=(v))
#define dev_get_drvdata(d) ((d)->drvdata)
#define dev_set_drvdata(d,v) ((d)->drvdata=(v))
#define DMA_BIT_MASK(n) ((1ULL<<(n))-1)
#define DMA_BIDIRECTIONAL 0
#define DMA_FROM_DEVICE 2
#define DMA_TO_DEVICE 1
#define GFP_KERNEL 0
#define __GFP_NOWARN 0x200
#define __GFP_COMP 0x400
#define GFP_ATOMIC 1
#define GFP_DMA 2
#define GFP_DMA32 4
#define __GFP_ZERO 8
#define ENOBUFS 105
#define EOPNOTSUPP 95
#define EAGAIN 11
#define ENOSPC 28
#define EINVAL 22
#define ENOMEM 12
#define EBUSY 16
#define EIO 5
#define ETIMEDOUT 110
#define ENODEV 19
#define PCI_D3cold 4
#define PCI_EXP_LNKCTL 0x10
#define PCI_EXP_DEVCTL2 0x28
#define PCI_EXP_LNKCTL_ASPM_L0S 0x01
#define PCI_EXP_LNKCTL_ASPM_L1 0x02
#define PCI_EXP_DEVCTL2_LTR_EN 0x0400
#define ENOENT 2
#define EPERM 1
#define ENOTSUPP 524

/* ---- phase-1 compile shims (not runtime semantics) ---- */
#define __release(x)
#define __acquire(x)
#define timer_container_of(var, timer, member) container_of(timer, __typeof__(*var), member)
struct lockdep_map { int dummy; };
struct lock_class_key { int dummy; };
#define lockdep_set_class(l,k) do {} while (0)
#define lockdep_init_map(m,n,k,c) do {} while (0)
#define lock_acquire(...) do {} while (0)
#define lock_release(...) do {} while (0)
struct module; 
#define THIS_MODULE ((struct module *)0)
#define IRQ_NONE 0
#define IRQ_HANDLED 1
#define IRQ_WAKE_THREAD 2
#define CONFIG_LOCKDEP 1
#define lock_map_acquire(m) do {} while (0)
#define lock_map_release(m) do {} while (0)
#define IRQF_SHARED 0x80
#define request_irq(i,h,f,n,d) 0
#define free_irq(i,d) do {} while (0)
#define IRQ_DISABLE_UNLAZY 0
#define WQ_HIGHPRI 0x10
#define WQ_UNBOUND 0x2
#define alloc_workqueue(n,f,m,...) ((struct workqueue_struct *)0)
#define destroy_workqueue(w) do {} while (0)
static inline void timer_delete(struct timer_list *t){(void)t;}
static inline void timer_delete_sync(struct timer_list *t){(void)t;}
#define for_each_possible_cpu(i) for ((i) = 0; (i) < 1; (i)++)
#define per_cpu_ptr(p,c) (p)
#define free_percpu(p) do {} while (0)
#define alloc_percpu(t) ((t *)0)
#define PCI_VENDOR_ID_INTEL 0x8086
#define PCI_COMMAND 0x04
#define PCI_COMMAND_INTX_DISABLE 0x0400
#define PCI_EXP_LNKSTA 0x12
#define PCI_EXP_LNKSTA_CLS 0x0f
#define PCIE_LINK_STATE_L0S 1
#define PCIE_LINK_STATE_L1 2
#define PCIE_LINK_STATE_CLKPM 4
struct pci_device_id { u32 vendor, device, subvendor, subdevice, class, class_mask; unsigned long driver_data; };
#define PCI_DEVICE(v,d) .vendor=(v), .device=(d)
#define PCI_DEVICE_DATA(v,d,data) .vendor=(v), .device=(d), .driver_data=(unsigned long)(data)
#define PCI_ANY_ID (~0U)
#define PCI_SLOT(devfn) (((devfn) >> 3) & 0x1f)
#define PCI_FUNC(devfn) ((devfn) & 0x7)
#define PCI_DEVFN(slot,func) ((((slot) & 0x1f) << 3) | ((func) & 0x7))
#define KOBJ_CHANGE 0
struct pci_bus { struct pci_bus *parent; };
struct acpi_device;
#define ACPI_TYPE_INTEGER 1
union acpi_object { int type; struct { u64 value; } integer; struct { u32 length; u8 *pointer; } buffer; };
#define ACPI_FREE(p) do {} while (0)
struct acpi_object_list;
static inline union acpi_object *acpi_evaluate_dsm(void *h, void *g, int r, int f, void *a){(void)h;(void)g;(void)r;(void)f;(void)a; return 0;}
#define ERFKILL 132
#define EOPNOTSUPP 95
#define ENOBUFS 105
struct skb_shared_info { u8 nr_frags; u8 tx_flags; unsigned short gso_size; unsigned short gso_segs; struct { unsigned long page_link; unsigned int offset, length; } frags[17]; };
typedef struct { unsigned long page_link; unsigned int offset, length; } skb_frag_t;
#define skb_shinfo(skb) ((struct skb_shared_info *)((skb)->end - sizeof(struct skb_shared_info)))
#define skb_frag_size(f) ((f)->length)
#define skb_frag_off(f) ((f)->offset)
#define skb_frag_page(f) ((f)->page_link)
#define IEEE80211_CCMP_MIC_LEN 8
#define IEEE80211_TKIP_ICV_LEN 4
#define IEEE80211_WEP_IV_LEN 4
#define IEEE80211_WEP_ICV_LEN 4
#define IEEE80211_QOS_CTL_A_MSDU_PRESENT 0x80
#define IEEE80211_QOS_CTL_TID_MASK 0x000f
struct ieee80211_qos_ctl { u8 *data; };
static inline int ieee80211_get_hdrlen_from_skb(struct sk_buff *skb){(void)skb; return 24;}
static inline u8 *ieee80211_get_qos_ctl(void *hdr){(void)hdr; return 0;}

#define list_entry(ptr,type,member) container_of(ptr,type,member)
#define list_first_entry(ptr,type,member) list_entry((ptr)->next,type,member)
#define list_next_entry(pos,member) list_entry((pos)->member.next,__typeof__(*(pos)),member)
#define list_for_each_entry(pos,head,member) \
    for (pos = list_first_entry(head,__typeof__(*pos),member); \
         &pos->member != (head); pos = list_next_entry(pos,member))
#define INIT_LIST_HEAD(l) do { (l)->next=(l); (l)->prev=(l); } while (0)
#define LIST_HEAD(n) struct list_head n = { &(n), &(n) }
#define list_add(n,h) do { (n)->next=(h)->next; (n)->prev=(h); (h)->next->prev=(n); (h)->next=(n); } while (0)
#define list_add_tail(n,h) do { (n)->next=(h); (n)->prev=(h)->prev; (h)->prev->next=(n); (h)->prev=(n); } while (0)
#define list_del(n) do { (n)->next->prev=(n)->prev; (n)->prev->next=(n)->next; } while (0)
#define list_del_init(n) do { list_del(n); INIT_LIST_HEAD(n); } while (0)
#define list_empty(h) ((h)->next == (h))
#define skb_walk_frags(skb, iter) for (struct sk_buff *iter = 0; iter; iter = 0)
#define for_each_set_bit(bit, addr, size) for ((bit)=0; (bit)<(size); (bit)++)

#define for_each_pci_dev(p) for ((p) = 0; (p); (p) = 0)
static inline struct pci_dev *pci_get_slot(struct pci_bus *b, unsigned int d){(void)b;(void)d; return 0;}
static inline const struct pci_device_id *pci_match_id(const struct pci_device_id *ids, struct pci_dev *p){(void)ids;(void)p; return 0;}
static inline void pci_dev_put(struct pci_dev *p){(void)p;}
static inline void pci_lock_rescan_remove(void){}
static inline void pci_unlock_rescan_remove(void){}
static inline int kobject_uevent_env(struct kobject *k, int e, char **p){(void)k;(void)e;(void)p; return 0;}

/* ---- phase-1.5 completeness stubs (compile only) ---- */
#define MAX_ERRNO 4095
#define IS_ERR(p) ((unsigned long)(p) >= (unsigned long)-MAX_ERRNO)
#define PTR_ERR(p) ((long)(p))
#define ERR_PTR(e) ((void *)(long)(e))
#define to_pci_dev(d) container_of(d, struct pci_dev, dev)
#define netdev_priv(n) ((void *)((char *)(n) + 64))
static inline void set_bit(int n, volatile unsigned long *p){*p |= 1UL<<n;}
static inline void clear_bit(int n, volatile unsigned long *p){*p &= ~(1UL<<n);}
static inline int test_bit(int n, const volatile unsigned long *p){return (*p>>n)&1;}
static inline int test_and_set_bit(int n, volatile unsigned long *p){int o=test_bit(n,p); set_bit(n,p); return o;}
static inline int test_and_clear_bit(int n, volatile unsigned long *p){int o=test_bit(n,p); clear_bit(n,p); return o;}
static inline int hweight32(u32 x){return __builtin_popcount(x);}
static inline int is_power_of_2(unsigned long n){return n && !(n&(n-1));}
#define round_down(x,y) ((x) & ~((y)-1))
#define rounddown_pow_of_two(n) (1UL << (31 - __builtin_clz((unsigned long)(n))))
#define time_after(a,b) ((long)((b)-(a)) < 0)
#define time_before(a,b) time_after(b,a)
#define INIT_WORK(w,f) do { (w)->func=(f); } while (0)
#define INIT_DELAYED_WORK(w,f) do { (w)->work.func=(f); } while (0)
static inline bool queue_delayed_work(int wq, struct delayed_work *w, unsigned long d){(void)wq;(void)w;(void)d; return true;}
static inline bool schedule_delayed_work(struct delayed_work *w, unsigned long d){(void)w;(void)d; return true;}
static inline void cancel_delayed_work_sync(struct delayed_work *w){(void)w;}
static inline void flush_delayed_work(struct delayed_work *w){(void)w;}
static inline void mutex_destroy(struct mutex *m){(void)m;}
static inline void spin_lock_nested(spinlock_t *l, int c){(void)l;(void)c;}
static inline void local_bh_disable(void){}
static inline void local_bh_enable(void){}
static inline void cond_resched(void){}
static inline int num_online_cpus(void){return 1;}
static inline void dump_stack(void){}
static inline int net_ratelimit(void){return 0;}
static inline void napi_synchronize(const struct napi_struct *n){(void)n;}
static inline void netif_napi_del(struct napi_struct *n){(void)n;}
static inline bool __napi_schedule(struct napi_struct *n){(void)n; return true;}
static inline int try_module_get(struct module *m){(void)m; return 1;}
static inline void module_put(struct module *m){(void)m;}
struct page *alloc_page(gfp_t f);
struct page *alloc_pages(gfp_t f, unsigned int o);
void __free_page(struct page *p);
void __free_pages(struct page *p, unsigned int o);
void free_pages(unsigned long a, unsigned int o);
void *page_address(const struct page *p);
void get_page(struct page *p);
unsigned int get_order(unsigned long size);
void *kcalloc(size_t n, size_t s, gfp_t f);
void *kmemdup(const void *p, size_t n, gfp_t f);
void *vzalloc(size_t n);
void *kmem_cache_zalloc(void *c, gfp_t f);
void kmem_cache_free(void *c, void *p);
void *devm_kasprintf(struct device *d, gfp_t f, const char *fmt, ...);
int devm_request_threaded_irq(struct device *d, unsigned int i, int (*h)(int,void*), int (*t)(int,void*), unsigned long f, const char *n, void *c);
void *dmam_pool_create(const char *n, struct device *d, size_t s, size_t a, size_t b);
void *dma_pool_alloc(struct dma_pool *p, gfp_t f, dma_addr_t *a);
void dma_pool_free(struct dma_pool *p, void *v, dma_addr_t a);
int dma_set_mask_and_coherent(struct device *d, u64 m);
dma_addr_t dma_map_page(struct device *d, struct page *p, size_t o, size_t n, int dir);
dma_addr_t dma_map_page_attrs(struct device *d, struct page *p, size_t o, size_t n, int dir, unsigned long a);
void dma_unmap_page(struct device *d, dma_addr_t a, size_t n, int dir);
void dma_unmap_sgtable(struct device *d, struct sg_table *s, int dir, unsigned long a);
void dma_sync_single_for_cpu(struct device *d, dma_addr_t a, size_t n, int dir);
void dma_sync_single_for_device(struct device *d, dma_addr_t a, size_t n, int dir);
int pci_read_config_dword(struct pci_dev *p, int r, u32 *v);
int pci_read_config_word(struct pci_dev *p, int r, u16 *v);
int pci_write_config_word(struct pci_dev *p, int r, u16 v);
int pci_write_config_byte(struct pci_dev *p, int r, u8 v);
int pcie_capability_read_word(struct pci_dev *p, int r, u16 *v);
int pci_enable_msi(struct pci_dev *p);
int pci_enable_msix_range(struct pci_dev *p, struct msix_entry *e, int a, int b);
int pci_disable_link_state(struct pci_dev *p, int s);
int pci_pme_capable(struct pci_dev *p, int s);
int pci_reset_function(struct pci_dev *p);
void pci_stop_and_remove_bus_device(struct pci_dev *p);
void pci_rescan_bus(struct pci_bus *b);
struct pci_dev *pci_dev_get(struct pci_dev *p);
struct net_device *alloc_netdev_dummy(size_t s);
void free_netdev(struct net_device *n);
void *skb_frag_address(const skb_frag_t *f);
dma_addr_t skb_frag_dma_map(struct device *d, const skb_frag_t *f, size_t o, size_t n, int dir);
unsigned int skb_headlen(const struct sk_buff *s);
bool skb_is_nonlinear(const struct sk_buff *s);
void __skb_queue_head_init(struct sk_buff_head *l);
void __skb_queue_tail(struct sk_buff_head *l, struct sk_buff *s);
struct sk_buff *__skb_dequeue(struct sk_buff_head *l);
int __skb_linearize(struct sk_buff *s);
void skb_queue_splice_init(struct sk_buff_head *a, struct sk_buff_head *b);
bool skb_queue_empty(const struct sk_buff_head *l);
void wake_up(wait_queue_head_t *w);
void wake_up_all(wait_queue_head_t *w);
#define wait_event_timeout(w,c,t) ({ (void)(w); (c); 0; })
static inline unsigned long usecs_to_jiffies(unsigned int u){return u/1000;}
static inline unsigned int jiffies_to_msecs(unsigned long j){return (unsigned int)j;}
void mdelay(unsigned long m);
void udelay(unsigned long u);
void msleep(unsigned int m);
void usleep_range(unsigned long a, unsigned long b);
void readl(const volatile void *a);
void writel(u32 v, volatile void *a);
void writeb(u8 v, volatile void *a);
#define readl(a) (*(volatile u32 *)(a))
#define writel(v,a) (*(volatile u32 *)(a) = (u32)(v))
#define writeb(v,a) (*(volatile u8 *)(a) = (u8)(v))
#define IEEE80211_SEQ_TO_SN(s) (((s) >> 4) & 0xfff)
static inline int ieee80211_has_morefrags(__le16 fc){return !!(fc & 0x0400);}
static inline int ieee80211_is_data_qos(__le16 fc){return ((fc & 0x000c) == 0x0008) && ((fc & 0x0080) != 0);}
static inline unsigned int ieee80211_hdrlen(__le16 fc){(void)fc; return 24;}
#define le32_encode_bits(v,m) (((u32)(v) << __builtin_ctzl(m)) & (m))
#define u32_encode_bits(v,m) (((u32)(v) << __builtin_ctzl(m)) & (m))
#define u32_get_bits(v,m) (((v) & (m)) >> __builtin_ctzl(m))
#define u16_get_bits(v,m) (((v) & (m)) >> __builtin_ctz(m))
static inline void put_unaligned_le64(u64 v, void *p){__builtin_memcpy(p,&v,8);}
#define scnprintf(...) 0
#define snprintf(...) 0
#define maybe_trace_iwlwifi_dev_rx(...) do {} while (0)

static inline void synchronize_irq(unsigned int i){(void)i;}
static inline int irq_set_affinity_hint(unsigned int i, const void *m){(void)i;(void)m; return 0;}
static inline int atomic_read(const atomic_t *a){return a->counter;}
static inline void atomic_set(atomic_t *a, int v){a->counter=v;}
static inline void atomic_inc(atomic_t *a){a->counter++;}
static inline void atomic_dec(atomic_t *a){a->counter--;}
static inline int atomic_dec_if_positive(atomic_t *a){if(a->counter>0){a->counter--;return a->counter;}return -1;}
static inline void refcount_set(refcount_t *r, int v){r->refs=v;}
static inline bool refcount_dec_and_test(refcount_t *r){return --r->refs==0;}
#define list_replace_init(old,new) do { *(new)=*(old); INIT_LIST_HEAD(old); } while (0)
#define list_move(n,h) do { list_del(n); list_add(n,h); } while (0)
#define list_splice_tail(a,h) do {} while (0)
#define list_splice_tail_init(a,h) do {} while (0)
#define WARN_ONCE(c,f,...) (!!(c))
