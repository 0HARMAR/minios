/*
 * ABI-level platform layer for the vendored Linux wireless stack.
 *
 * Deliberately does not include Linux headers: it only provides the symbols
 * the stack references, with C ABI-compatible definitions.  Typed services
 * (skb/netdev/workqueue) will get their own header-aware implementation.
 */
#include <stdarg.h>
#include <stddef.h>

typedef unsigned long size_t_u;
typedef unsigned int gfp_t;

/* include/linux/gfp_types.h: ___GFP_ZERO = BIT(___GFP_ZERO_BIT) = 0x100. */
#ifndef __GFP_ZERO
#define __GFP_ZERO 0x100u
#endif

extern void klog(const char *fmt, ...);
extern void minios_log_flush(void);
extern unsigned long mini_vsnprintf(char *out, unsigned long cap,
                                    const char *fmt, va_list ap);
extern void *dma_alloc(unsigned long size, unsigned long align,
                       unsigned long long *phys);
extern void *dma_alloc_low(unsigned long size, unsigned long align,
                           unsigned long long *phys);
extern void *memcpy(void *dst, const void *src, unsigned long n);

/*
 * Called by every weak stub in stack_stubs.c on its first use.  A stub that
 * silently returns 0 makes the vendored Linux code take its "nothing to do"
 * branch, which is how whole bring-up steps (ACPI tables, TX power, crypto,
 * rfkill, ...) went missing without a trace.  Logging the first call of each
 * stub makes those omissions visible in the boot log, once per symbol.
 */
void minios_stub_hit(const char *name)
{
    static const char *seen[512];
    static unsigned int nseen;
    unsigned int i;

    for (i = 0; i < nseen; i++)
        if (seen[i] == name)
            return;

    if (nseen < sizeof(seen) / sizeof(seen[0]))
        seen[nseen++] = name;

    klog("STUB: %s\n", name);
}
extern void *memset(void *dst, int c, unsigned long n);
extern unsigned long strlen(const char *s);

/* ---------------- data ---------------- */
unsigned long jiffies;
unsigned long __per_cpu_offset[64];
/*
 * asm/current.h's get_current() is this_cpu_read_const(const_current_task)
 * on this build: the inline asm loads a pointer from
 * %gs:const_current_task.  GS base is zero here, so that is a plain load of
 * the symbol's contents.  The old weak "stub" was a function, so the load
 * read its opcode bytes and kmap_atomic()->pagefault_disable() dereferenced
 * a garbage task_struct.  There is no scheduler, but pagefault_disable()
 * only needs current->pagefault_disabled; a zeroed fake task is enough.
 */
static unsigned char minios_fake_current[65536] __attribute__((aligned(64)));
struct task_struct;
struct task_struct *current_task =
    (struct task_struct *)(void *)minios_fake_current;
struct task_struct *const_current_task =
    (struct task_struct *)(void *)minios_fake_current;
unsigned char __cpu_online_mask[64] = { 1 };
unsigned char __cpu_possible_mask[64] = { 1 };
int __preempt_count;
unsigned char _ctype[257];
char __this_module[4096];
void *system_unbound_wq = (void *)1;

char __SCK__cond_resched[64];
char __SCK__might_resched[64];
char __SCK__preempt_schedule[64];
void __SCT__cond_resched(void) {}
void __SCT__might_resched(void) {}
void __SCT__preempt_schedule(void) {}

/* ---------------- time base + polled scheduling ---------------- */
/*
 * HZ is 1000 in the vendored config, so one jiffy is one millisecond.  The TSC
 * is invariant on the target CPU and is calibrated once against the PIT.
 */
static unsigned int tsc_ticks_per_ms;
static unsigned long long tsc_base;

static unsigned long long read_tsc(void)
{
    unsigned int lo, hi;

    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((unsigned long long)hi << 32) | (unsigned long long)lo;
}

extern void delay_ms(unsigned int ms);

static void time_base_init(void)
{
    unsigned long long t0, t1;

    if (tsc_ticks_per_ms != 0)
        return;
    t0 = read_tsc();
    delay_ms(10);
    t1 = read_tsc();
    tsc_ticks_per_ms = (unsigned int)((t1 - t0) / 10u);
    if (tsc_ticks_per_ms == 0)
        tsc_ticks_per_ms = 1;
    tsc_base = t0;
}

static unsigned long monotonic_jiffies(void)
{
    time_base_init();
    return (unsigned long)((read_tsc() - tsc_base) / tsc_ticks_per_ms);
}

/*
 * Silent-spin failsafe.
 *
 * The transport polls hardware registers with udelay()/msleep() while it may
 * hold a spinlock with interrupts disabled, so neither the LAPIC watchdog nor
 * the log-storm guard can fire.  Those delay helpers are on every such polling
 * path, so count TSC time there: if the polled scheduler has not run for
 * WIFI_STALL_MS, the bring-up is wedged.  Persist one diagnostic line and
 * reset through the PCH so the test loop never needs a manual power cycle.
 *
 * The return address passed by the caller identifies the innermost delay user
 * (usually iwl_poll_bits_mask); resolve it against build/KERNEL.ELF.
 */
#define WIFI_STALL_MS 15000UL

static unsigned long long wifi_progress_ms;
static unsigned int wifi_tick_calls;
static int wifi_stall_armed;
static int wifi_stall_reported;
static const char *wifi_mark = "boot";

static void wifi_stall_reset(unsigned long pc)
{
    unsigned long long now = monotonic_jiffies();

    wifi_stall_reported = 1;
    klog("STALL: wifi no progress for %lu ms (mark=%s pc=0x%lx)\n",
         (unsigned long)(now - wifi_progress_ms), wifi_mark, pc);
    minios_log_flush();

    /* PCH reset: full reset (0x06) after asserting it (0x02). */
    __asm__ volatile("outb %0, %1" :: "a"((unsigned char)0x02),
                     "Nd"((unsigned short)0xCF9));
    __asm__ volatile("outb %0, %1" :: "a"((unsigned char)0x06),
                     "Nd"((unsigned short)0xCF9));
    for (;;)
        __asm__ volatile("cli; hlt");
}

void minios_wifi_mark(const char *what)
{
    wifi_mark = what;
    wifi_progress_ms = monotonic_jiffies();
    wifi_stall_armed = 1;
}

void minios_wifi_progress(void)
{
    wifi_progress_ms = monotonic_jiffies();
    wifi_stall_armed = 1;
}

void minios_wifi_tick(unsigned long pc)
{
    unsigned long long now;

    if (wifi_stall_reported)
        return;

    /*
     * Linux's jiffies is updated by the timer tick.  Here the clock only
     * advances in minios_poll(), but several upstream busy-wait loops expect
     * jiffies to move while they spin on a register with mdelay()/udelay()
     * (iwl_trans_sync_nmi_with_addr() is one: without this it never times
     * out and wedges the firmware-error path).  The delay path is the local
     * equivalent of that tick, so advance the clock here too.
     */
    now = monotonic_jiffies();
    jiffies = (unsigned long)now;

    if (!wifi_stall_armed) {
        minios_wifi_progress();
        return;
    }
    /* Sampling every 256 calls keeps the delay path cheap. */
    if ((++wifi_tick_calls & 0xffu) != 0)
        return;
    if (now - wifi_progress_ms > WIFI_STALL_MS)
        wifi_stall_reset(pc);
}

struct iwl_trans;
extern struct iwl_trans *wifi_trans;
extern int iwl_pcie_irq_handler(int irq, void *dev_id);

extern void minios_irq_dispatch(void);
extern void minios_irq_dispatch_msix(void);
extern int minios_msix_enabled(void);
extern int minios_device_irq_pending(void);

/*
 * There is no interrupt controller in this environment.  The device may
 * signal through the legacy CSR_INT/CSR_FH_INT_STATUS registers or through
 * the DRAM ICT table (legacy path with MSI-X disabled).  The only source of
 * truth is the registered handler: let it read both and return IRQ_NONE when
 * there is nothing to do.  Gating on CSR_INT here made ICT-only interrupts
 * invisible to the driver.
 */
static void poll_device(void)
{
    if (minios_msix_enabled())
        return; /* MSI-X is dispatched from the IDT, not polled here */
    if (wifi_trans != (struct iwl_trans *)0 && minios_device_irq_pending())
        (void)iwl_pcie_irq_handler(0, (void *)wifi_trans);
}

extern void minios_wq_run(void);

/* Current time in jiffies (TSC based, 1 tick == 1 ms == CONFIG_HZ 1000). */
unsigned long minios_jiffies(void)
{
    return monotonic_jiffies();
}

/*
 * One polling step: service the device, advance jiffies and run any delayed
 * work whose deadline has passed (scan engine, timeouts, regulatory work).
 */
void minios_poll(void)
{
    {
        extern void minios_watchdog_kick(void);
        extern void minios_watchdog_poll(void);

        minios_watchdog_kick();
        minios_watchdog_poll();
    }

    minios_wifi_progress();
    poll_device();
    jiffies = monotonic_jiffies();
    minios_wq_run();
}

/*
 * Linux's wait_event_timeout() calls schedule_timeout(__ret) once per
 * iteration.  There is no scheduler here, so one "sleep" means: service the
 * device once, wait 1 ms, advance jiffies and return the time left.
 *
 * This is what makes firmware ALIVE/NVM waits work: without it the timeout
 * expires in the first iteration (jiffies never moved) and no RX is polled, so
 * the firmware never gets a chance to answer.
 */
long schedule_timeout(long timeout)
{
    minios_poll();
    delay_ms(1);
    if (timeout > 1)
        return timeout - 1;
    return 0;
}


/* ---------------- libc ---------------- */
int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t_u n)
{
    while (n && *a && *a == *b) { a++; b++; n--; }
    return n ? (unsigned char)*a - (unsigned char)*b : 0;
}

char *strcpy(char *d, const char *s)
{
    char *r = d;
    while ((*d++ = *s++) != 0) {}
    return r;
}

void *bsearch(const void *key, const void *base, size_t_u n, size_t_u size,
              int (*cmp)(const void *, const void *))
{
    const unsigned char *b = base;
    size_t_u lo = 0, hi = n;
    while (lo < hi) {
        size_t_u mid = (lo + hi) / 2;
        int r = cmp(key, b + mid * size);
        if (r == 0) return (void *)(b + mid * size);
        if (r < 0) hi = mid; else lo = mid + 1;
    }
    return NULL;
}

/* ---------------- libc-style formatting ---------------- */
/*
 * The vendored stack calls snprintf()/sprintf()/scnprintf() directly.  With
 * the auto-generated stubs they returned 0 and wrote nothing, which silently
 * produced empty firmware-version strings, device names and regulatory data.
 */
int vsnprintf(char *buf, unsigned long size, const char *fmt, va_list args)
{
    extern unsigned long mini_vsnprintf(char *out, unsigned long cap,
                                        const char *fmt, va_list ap);

    return (int)mini_vsnprintf(buf, size, fmt, args);
}

int snprintf(char *buf, unsigned long size, const char *fmt, ...)
{
    extern unsigned long mini_vsnprintf(char *out, unsigned long cap,
                                        const char *fmt, va_list ap);
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = (int)mini_vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return n;
}

int scnprintf(char *buf, unsigned long size, const char *fmt, ...)
{
    extern unsigned long mini_vsnprintf(char *out, unsigned long cap,
                                        const char *fmt, va_list ap);
    va_list ap;
    unsigned long n;

    va_start(ap, fmt);
    n = mini_vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    if (size == 0)
        return 0;
    return (int)(n < size ? n : size - 1);
}

int sprintf(char *buf, const char *fmt, ...)
{
    extern unsigned long mini_vsnprintf(char *out, unsigned long cap,
                                        const char *fmt, va_list ap);
    va_list ap;
    unsigned long n;

    va_start(ap, fmt);
    n = mini_vsnprintf(buf, 4096, fmt, ap); /* sprintf is unbounded by design */
    va_end(ap);
    return (int)n;
}

/* ---------------- timing helpers ---------------- */
/*
 * udelay(n) with a constant n expands to __const_udelay(n * 0x10c7), where
 * 0x10c7 == 2^32 / 1e6.  The stub made every register delay in the transport
 * (APM, reset, NIC access) a no-op.
 */
void __const_udelay(unsigned long xloops)
{
    extern void delay_us(unsigned int us);
    unsigned int us = (unsigned int)((xloops + 4294UL) / 4295UL);

    if (us != 0) {
        minios_wifi_tick((unsigned long)__builtin_return_address(0));
        delay_us(us);
    }
}

/* HZ is 1000 in the vendored config: one jiffy is one millisecond. */
unsigned long __msecs_to_jiffies(const unsigned int m)
{
    return (unsigned long)m;
}

unsigned long __usecs_to_jiffies(const unsigned int u)
{
    return (unsigned long)((u + 999u) / 1000u);
}

/* NAPI is driven synchronously from the poll loop; there is no state to flip. */
void napi_enable(void *n) { (void)n; }
void napi_disable(void *n) { (void)n; }

/* ---------------- printk ---------------- */
static void vprint(const char *fmt, va_list ap)
{
    char buf[512];
    mini_vsnprintf(buf, sizeof(buf), fmt, ap);
    klog("%s", buf);
}

int _printk(const char *fmt, ...)
{ va_list ap; va_start(ap, fmt); vprint(fmt, ap); va_end(ap); return 0; }

int __warn_printk(const char *fmt, ...)
{ va_list ap; va_start(ap, fmt); vprint(fmt, ap); va_end(ap); return 0; }

void _dev_printk(const char *level, const void *dev, const char *fmt, ...)
{ va_list ap; (void)level; (void)dev; va_start(ap, fmt); vprint(fmt, ap); va_end(ap); }
void _dev_info(const void *dev, const char *fmt, ...)
{ va_list ap; (void)dev; va_start(ap, fmt); vprint(fmt, ap); va_end(ap); }
void _dev_warn(const void *dev, const char *fmt, ...)
{ va_list ap; (void)dev; va_start(ap, fmt); vprint(fmt, ap); va_end(ap); }
void _dev_err(const void *dev, const char *fmt, ...)
{ va_list ap; (void)dev; va_start(ap, fmt); vprint(fmt, ap); va_end(ap); }

/* ---------------- bitops ---------------- */
unsigned long _find_first_bit(const unsigned long *addr, unsigned long size)
{
    unsigned long i;
    for (i = 0; i < size; i++)
        if (addr[i / 64] & (1UL << (i % 64))) return i;
    return size;
}

unsigned long _find_next_bit(const unsigned long *addr, unsigned long size,
                             unsigned long offset)
{
    unsigned long i;
    for (i = offset; i < size; i++)
        if (addr[i / 64] & (1UL << (i % 64))) return i;
    return size;
}

unsigned int __sw_hweight32(unsigned int w) { return __builtin_popcount(w); }
unsigned long __sw_hweight64(unsigned long long w) { return __builtin_popcountll(w); }

unsigned long *bitmap_zalloc(unsigned int nbits, gfp_t flags)
{
    unsigned long bytes = ((nbits + 63) / 64) * sizeof(unsigned long);
    unsigned long long pa = 0;
    void *p;

    (void)flags;
    /*
     * dma_alloc() rejects a NULL phys out-parameter, so the old
     * "memset(dma_alloc(bytes, 8, NULL), 0, bytes)" always returned NULL:
     * page 0 is identity mapped here, so the stray memset did not fault and
     * the failure only surfaced as -ENOMEM several call levels up.
     */
    p = dma_alloc(bytes, 8, &pa);
    if (!p)
        return (unsigned long *)0;
    return memset(p, 0, bytes);
}

void bitmap_free(const unsigned long *bitmap) { (void)bitmap; }

int __bitmap_subset(const unsigned long *a, const unsigned long *b,
                    unsigned int nbits)
{
    unsigned int i;
    for (i = 0; i < nbits; i++)
        if ((a[i / 64] & (1UL << (i % 64))) &&
            !(b[i / 64] & (1UL << (i % 64)))) return 0;
    return 1;
}

/* ---------------- alloc ---------------- */
struct km_hdr { size_t_u size; size_t_u magic; };
#define KM_MAGIC 0x4b4d41474943UL

void *__kmalloc_noprof(size_t_u size, gfp_t flags)
{
    struct km_hdr *h;
    unsigned long long pa = 0;

    /*
     * No per-allocation logging: the bring-up path allocates hundreds of
     * skbs/objects, and one klog line per allocation overruns both the 16 KiB
     * log buffer and the screen.  Failures are still reported below.
     */
    h = dma_alloc_low(sizeof(*h) + size, 16, &pa);
    if (!h) {
        klog("KM: out of memory for %lu bytes\n", (unsigned long)size);
        return NULL;
    }
    h->size = size;
    h->magic = KM_MAGIC;
    /* Linux's kzalloc() is __kmalloc() with __GFP_ZERO; without honouring the
     * flag every kzalloc'ed object (ieee80211_local, mac80211's hash tables,
     * the iwlwifi contexts) came back filled with whatever the pool held. */
    if (flags & __GFP_ZERO)
        memset(h + 1, 0, size);
    return h + 1;
}

void *krealloc_noprof(const void *p, size_t_u size, gfp_t flags)
{
    struct km_hdr *h;
    void *n;
    size_t_u old = 0;
    if (!p) return __kmalloc_noprof(size, flags);
    h = (struct km_hdr *)p - 1;
    if (h->magic == KM_MAGIC) old = h->size;
    n = __kmalloc_noprof(size, flags);
    if (!n) return NULL;
    if (old) memcpy(n, p, old < size ? old : size);
    else memcpy(n, p, size);
    return n;
}

void *kmemdup_noprof(const void *src, size_t_u size, gfp_t flags)
{
    void *p = __kmalloc_noprof(size, flags);
    if (p) memcpy(p, src, size);
    return p;
}

/* Linux's ksize(): report the allocation size; skb_build()/krealloc use it. */
size_t_u ksize(const void *p)
{
    const struct km_hdr *h;

    if (!p)
        return 0;
    h = (const struct km_hdr *)p - 1;
    return h->magic == KM_MAGIC ? h->size : 0;
}

void *kmemdup_array(const void *src, size_t_u n, size_t_u size, gfp_t flags)
{
    return kmemdup_noprof(src, n * size, flags);
}

void *kvmemdup(const void *src, size_t_u size, gfp_t flags)
{
    return kmemdup_noprof(src, size, flags);
}
void *__kmalloc_cache_noprof(void *cache, gfp_t flags, size_t_u size)
{ (void)cache; return __kmalloc_noprof(size, flags); }
void *__kmalloc_large_noprof(size_t_u size, gfp_t flags)
{ return __kmalloc_noprof(size, flags); }
void *__kvmalloc_node_noprof(size_t_u size, gfp_t flags, int node)
{ (void)node; return __kmalloc_noprof(size, flags); }
void kfree(const void *p) { (void)p; }
void kfree_sensitive(const void *p) { (void)p; }
void *vmalloc(size_t_u size) { return __kmalloc_noprof(size, 0); }
void vfree(const void *p) { (void)p; }
void *vzalloc(size_t_u size) { return __kmalloc_noprof(size, __GFP_ZERO); }
void *vzalloc_noprof(size_t_u size) { return __kmalloc_noprof(size, __GFP_ZERO); }
void *kvmalloc(size_t_u size, gfp_t flags) { return __kmalloc_noprof(size, flags); }
void *kvzalloc(size_t_u size, gfp_t flags) { return __kmalloc_noprof(size, flags | __GFP_ZERO); }
void kvfree(const void *p) { (void)p; }

void *kmem_cache_create(const char *name, unsigned int size, unsigned int align,
                        unsigned long flags, void (*ctor)(void *))
{ (void)name; (void)size; (void)align; (void)flags; (void)ctor; return (void *)1; }
void kmem_cache_destroy(void *c) { (void)c; }
void *kmem_cache_alloc(void *c, gfp_t f) { (void)c; (void)f; return __kmalloc_noprof(64, 0); }
void kmem_cache_free(void *c, void *p) { (void)c; (void)p; }

/* ---------------- locks / RCU ---------------- */
void _raw_spin_lock(void *l) { (void)l; }
void _raw_spin_unlock(void *l) { (void)l; }
void _raw_spin_lock_bh(void *l) { (void)l; }
void _raw_spin_unlock_bh(void *l) { (void)l; }
unsigned long _raw_spin_lock_irqsave(void *l) { (void)l; return 0; }
void _raw_spin_unlock_irqrestore(void *l, unsigned long f) { (void)l; (void)f; }
void _raw_spin_lock_irq(void *l) { (void)l; }
void _raw_spin_unlock_irq(void *l) { (void)l; }
int _raw_spin_trylock_bh(void *l) { (void)l; return 1; }
void _raw_read_lock_bh(void *l) { (void)l; }
void _raw_read_unlock_bh(void *l) { (void)l; }
void __mutex_init(void *m, const char *n, void *k) { (void)m; (void)n; (void)k; }
void __init_waitqueue_head(void *w, const char *n, void *k) { (void)w; (void)n; (void)k; }
void __wake_up(void *w, unsigned int mode, int nr, void *key)
{ (void)w; (void)mode; (void)nr; (void)key; }
void __rcu_read_lock(void) {}
void __rcu_read_unlock(void) {}
void synchronize_rcu(void) {}
void call_rcu(void *head, void (*func)(void *)) { (void)head; (void)func; }
unsigned int jiffies_to_msecs(unsigned long j) { return (unsigned int)j; }
unsigned long jiffies_to_usecs(unsigned long j) { return j * 1000UL; }

int __popcountdi2(unsigned long long v) { int n = 0; while (v) { n += (int)(v & 1); v >>= 1; } return n; }

void *vmalloc_noprof(size_t_u size) { return __kmalloc_noprof(size, 0); }
int is_vmalloc_addr(const void *p) { (void)p; return 0; }
