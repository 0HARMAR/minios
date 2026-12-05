/*
 * Kernel services needed by the ported Linux net/core/skbuff.c.
 *
 * The file is kept verbatim upstream; this layer only supplies the handful of
 * kernel-core symbols it references.  Names that are on the real WiFi path
 * (the skb cache and the kmalloc reserve path) get working implementations;
 * the rest are unreachable helpers (socket zerocopy, splice, XFRM, rbtree
 * purge, ...) and are weak no-ops so a later real port can override them
 * without touching this file or the Linux source.
 */
typedef unsigned long size_t_u;
typedef unsigned int gfp_t;

extern void *__kmalloc_noprof(size_t_u size, gfp_t flags);
extern void kfree(const void *p);

/* ---------------- data symbols ---------------- */
/*
 * skbuff.c only reads these fields on paths this port does not use yet
 * (skb_init, defer-free, splice).  They must be real storage: referencing a
 * weak *function* as a data symbol would read opcode bytes.  The zeroed
 * caches are fine because the allocator shims below ignore the cache pointer.
 */
__attribute__((weak, aligned(64))) char net_hotdata[8192];
__attribute__((weak, aligned(8))) char memalloc_socks_key[64];
__attribute__((weak, aligned(64))) char init_user_ns[4096];
__attribute__((weak, aligned(64))) char softnet_data[8192];
__attribute__((weak)) char nosteal_pipe_buf_ops[64];
__attribute__((weak)) int nr_cpu_ids = 1;
__attribute__((weak)) int cpu_number;
__attribute__((weak)) int numa_node = -1;

/* ---------------- skb cache / kmalloc hot path ---------------- */
/*
 * The real skbuff_cache is created by skb_init(), an initcall this kernel
 * never runs.  A generic 1 KiB object covers struct sk_buff, fclones and the
 * skb_small_head_cache object (measured: struct sk_buff 224 bytes,
 * skb_shared_info 320 bytes, small-head cache object 704 bytes).
 */
__attribute__((weak))
void *kmem_cache_alloc_node_noprof(void *cache, gfp_t flags, int node)
{
    (void)cache;
    (void)node;
    return __kmalloc_noprof(1024, flags);
}

__attribute__((weak))
void *__kmalloc_node_track_caller_noprof(size_t_u size, gfp_t flags,
                                         int node, unsigned long caller)
{
    (void)node;
    (void)caller;
    return __kmalloc_noprof(size, flags);
}

__attribute__((weak))
int kmem_cache_alloc_bulk_noprof(void *cache, gfp_t flags, size_t_u n,
                                 void **p)
{
    size_t_u i;

    (void)cache;
    for (i = 0; i < n; i++) {
        p[i] = __kmalloc_noprof(1024, flags);
        if (!p[i]) {
            while (i > 0)
                kfree(p[--i]);
            return 0;
        }
    }
    return (int)n;
}

__attribute__((weak))
void kmem_cache_free_bulk(void *cache, size_t_u n, void **p)
{
    size_t_u i;

    (void)cache;
    for (i = 0; i < n; i++)
        kfree(p[i]);
}

__attribute__((weak))
unsigned int kmem_cache_size(void *cache)
{
    (void)cache;
    return 1024;
}

__attribute__((weak))
size_t_u kmalloc_size_roundup(size_t_u size)
{
    return size;
}

__attribute__((weak))
size_t_u ksize(const void *p)
{
    (void)p;
    return 0;
}

__attribute__((weak))
int gfp_pfmemalloc_allowed(gfp_t flags)
{
    (void)flags;
    return 0;
}

/* ---------------- unreachable helpers ---------------- */
__attribute__((weak)) void __folio_put(void *page) { (void)page; }
__attribute__((weak)) void *__page_frag_alloc_align(void) { return (void *)0; }
__attribute__((weak)) void page_frag_free(void *addr) { (void)addr; }
__attribute__((weak)) void __sock_wfree(void *skb) { (void)skb; }
__attribute__((weak)) void sock_wfree(void *skb) { (void)skb; }
__attribute__((weak)) void tcp_wfree(void *skb) { (void)skb; }
__attribute__((weak)) void sk_free(void *sk) { (void)sk; }
__attribute__((weak)) void sk_error_report(void *sk) { (void)sk; }
__attribute__((weak)) int sk_page_frag_refill(void) { return 0; }
__attribute__((weak)) void skb_set_owner_w(void *skb, void *sk)
{ (void)skb; (void)sk; }
__attribute__((weak)) long skb_network_protocol(void) { return 0; }
__attribute__((weak)) void netdev_rx_csum_fault(void) {}
__attribute__((weak)) void dst_release(void *dst) { (void)dst; }
__attribute__((weak)) void __xfrm_state_destroy(void *x) { (void)x; }
__attribute__((weak)) void nf_conntrack_destroy(void *ct) { (void)ct; }
__attribute__((weak)) void *xas_find(void) { return (void *)0; }
__attribute__((weak)) void *rb_first(void) { return (void *)0; }
__attribute__((weak)) void *rb_next(void) { return (void *)0; }
__attribute__((weak)) int rcuref_get_slowpath(void) { return 0; }
__attribute__((weak)) void kick_defer_list_purge(void) {}
__attribute__((weak)) long sock_sendmsg(void) { return 0; }
__attribute__((weak)) long sock_sendmsg_locked(void) { return 0; }
__attribute__((weak)) long sock_no_sendmsg_locked(void) { return 0; }
__attribute__((weak)) void sock_efree(void *sk) { (void)sk; }
__attribute__((weak)) void sock_edemux(void *sk) { (void)sk; }
__attribute__((weak)) void *sock_omalloc(void) { return (void *)0; }
__attribute__((weak)) long splice_to_pipe(void) { return 0; }
__attribute__((weak)) long iov_iter_bvec(void) { return 0; }
__attribute__((weak)) long iov_iter_kvec(void) { return 0; }
__attribute__((weak)) long iov_iter_revert(void) { return 0; }
__attribute__((weak)) long iov_iter_extract_pages(void) { return 0; }
__attribute__((weak)) long __zerocopy_sg_from_iter(void) { return 0; }
__attribute__((weak)) long csum_and_copy_from_user(void) { return 0; }
__attribute__((weak)) long csum_partial_copy_nocheck(void) { return 0; }
__attribute__((weak)) long csum_ipv6_magic(void) { return 0; }
__attribute__((weak)) int capable(void) { return 0; }
__attribute__((weak)) int file_ns_capable(void) { return 0; }
__attribute__((weak)) void free_uid(void *uid) { (void)uid; }
__attribute__((weak)) long tcp_get_timestamping_opt_stats(void) { return 0; }

/* ---------------- whole-file kernel/dma compatibility ---------------- */
/*
 * kernel/dma/mapping.c and direct.c are the unmodified Linux implementations.
 * These are the remaining environment symbols: page allocator aliases, the
 * single-node NUMA state, and the devres/mmap helpers that are unreachable
 * without an IOMMU or a userspace mmap path.
 */
extern void *alloc_pages_noprof(unsigned int gfp, unsigned int order);

__attribute__((weak))
void *__alloc_pages_noprof(unsigned int gfp, unsigned int order)
{
    return alloc_pages_noprof(gfp, order);
}

__attribute__((weak))
void *__kmalloc_cache_noprof(void *cache, unsigned int flags,
                             unsigned long size)
{
    (void)cache;
    return __kmalloc_noprof(size, flags);
}

__attribute__((weak)) unsigned long max_pfn = 1UL << 20;
__attribute__((weak)) unsigned long node_states[1] = { 1 };
__attribute__((weak)) const char *dev_driver_string(const void *dev)
{
    (void)dev;
    return "minios";
}

__attribute__((weak)) unsigned long dma_pgprot(void *dev, unsigned long prot,
                                               unsigned long attrs)
{
    (void)dev; (void)attrs;
    return prot;
}

__attribute__((weak)) int remap_pfn_range(void) { return -1; }
__attribute__((weak)) void vunmap(void) {}
__attribute__((weak)) int walk_system_ram_range(void) { return 0; }
__attribute__((weak)) int is_vmalloc_addr(const void *addr)
{
    (void)addr;
    return 0;
}

__attribute__((weak)) int sg_alloc_table(void) { return -1; }
__attribute__((weak)) void sg_free_table(void) {}

__attribute__((weak))
void *__devres_alloc_node(void *release, unsigned long size,
                          unsigned int gfp, int nid)
{
    (void)release; (void)nid;
    /* devres_alloc() callers expect zeroed managed memory. */
    return __kmalloc_noprof(size, gfp | 0x100u);
}

__attribute__((weak)) void devres_add(void *dev, void *res)
{ (void)dev; (void)res; }
__attribute__((weak)) void devres_destroy(void) {}
__attribute__((weak)) void devres_free(void *p) { kfree(p); }
__attribute__((weak)) int devres_release(void) { return 0; }

__attribute__((weak))
void *__kmalloc_cache_node_noprof(void *cache, unsigned int flags,
                                  int node, unsigned long size)
{
    (void)cache; (void)node;
    return __kmalloc_noprof(size, flags);
}

__attribute__((weak)) int sysfs_emit(void *buf, const char *fmt, ...)
{ (void)buf; (void)fmt; return 0; }
__attribute__((weak)) int sysfs_emit_at(void *buf, unsigned int off,
                                        const char *fmt, ...)
{ (void)buf; (void)off; (void)fmt; return 0; }
__attribute__((weak)) int device_create_file(void *dev, const void *attr)
{ (void)dev; (void)attr; return 0; }
__attribute__((weak)) void device_remove_file(void *dev, const void *attr)
{ (void)dev; (void)attr; }
__attribute__((weak)) char init_on_alloc[8];
__attribute__((weak)) char init_on_free[8];
