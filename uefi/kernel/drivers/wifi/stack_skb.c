/* Minimal linear sk_buff implementation for the UEFI wireless stack. */
#include <linux/skbuff.h>
#include <linux/netdevice.h>
#include <linux/gfp.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/errno.h>
#include <net/netmem.h>

struct sk_buff *__alloc_skb(unsigned int size, gfp_t gfp_mask,
                            int flags, int node)
{
    struct sk_buff *skb;
    unsigned int data_size = SKB_DATA_ALIGN(size);
    (void)flags; (void)node;

    skb = kzalloc(sizeof(*skb) + data_size +
                  sizeof(struct skb_shared_info), gfp_mask);
    if (!skb)
        return NULL;
    skb->head = (unsigned char *)(skb + 1);
    skb->data = skb->head;
    skb->tail = 0;
    skb->end = data_size;
    skb->len = 0;
    skb->data_len = 0;
    skb->truesize = sizeof(*skb) + data_size;
    skb->cloned = 0;
    return skb;
}

struct sk_buff *__netdev_alloc_skb(struct net_device *dev, unsigned int len,
                                   gfp_t gfp_mask)
{
    (void)dev;
    return __alloc_skb(len + NET_SKB_PAD, gfp_mask, 0, 0);
}



int skb_copy_bits(const struct sk_buff *skb, int offset, void *to, int len)
{
    unsigned int linear = skb_headlen(skb);
    unsigned char *dst = to;
    int ofs = offset;
    int left = len;
    int i, nfrags;

    if (offset < 0 || len < 0 || offset + len > (int)skb->len)
        return -EFAULT;

    if ((unsigned int)(offset + len) <= linear) {
        memcpy(to, skb->data + offset, len);
        return 0;
    }

    if (ofs < (int)linear) {
        int n = (int)linear - ofs;

        memcpy(dst, skb->data + ofs, n);
        dst += n;
        left -= n;
        ofs = 0;
    } else {
        ofs -= (int)linear;
    }

    nfrags = skb_shinfo(skb)->nr_frags;
    for (i = 0; i < nfrags && left > 0; i++) {
        const skb_frag_t *frag = &skb_shinfo(skb)->frags[i];
        unsigned int fsz = skb_frag_size(frag);
        unsigned char *addr = skb_frag_address(frag);
        int n;

        if (ofs >= (int)fsz) {
            ofs -= (int)fsz;
            continue;
        }
        n = (int)fsz - ofs;
        if (n > left)
            n = left;
        memcpy(dst, addr + ofs, n);
        dst += n;
        left -= n;
        ofs = 0;
    }

    return left == 0 ? 0 : -EFAULT;
}

struct sk_buff *skb_clone(struct sk_buff *skb, gfp_t gfp_mask)
{
    struct sk_buff *n = kzalloc(sizeof(*n), gfp_mask);
    if (!n) return NULL;
    *n = *skb;
    n->cloned = 1;
    n->next = n->prev = NULL;
    return n;
}

struct sk_buff *skb_copy(const struct sk_buff *skb, gfp_t gfp_mask)
{
    struct sk_buff *n = __alloc_skb(skb->len, gfp_mask, 0, 0);
    if (!n) return NULL;
    memcpy(n->head, skb->data, skb->len);
    skb_put(n, skb->len);
    return n;
}

struct sk_buff *skb_copy_expand(const struct sk_buff *skb, int newheadroom,
                                int newtailroom, gfp_t gfp_mask)
{
    struct sk_buff *n = __alloc_skb(newheadroom + skb->len + newtailroom,
                                    gfp_mask, 0, 0);
    if (!n) return NULL;
    skb_reserve(n, newheadroom);
    memcpy(skb_put(n, skb->len), skb->data, skb->len);
    return n;
}


struct sk_buff *skb_dequeue(struct sk_buff_head *list)
{
    struct sk_buff *skb = list->next;
    if (skb == (struct sk_buff *)list) return NULL;
    list->next = skb->next;
    skb->next->prev = (struct sk_buff *)list;
    list->qlen--;
    skb->next = skb->prev = NULL;
    return skb;
}


void skb_queue_purge_reason(struct sk_buff_head *list, enum skb_drop_reason reason)
{
    struct sk_buff *skb;
    (void)reason;
    while ((skb = skb_dequeue(list)) != NULL)
        kfree_skb(skb);
}

int skb_ensure_writable(struct sk_buff *skb, unsigned int write_len)
{
    (void)skb; (void)write_len; return 0;
}

int skb_checksum_help(struct sk_buff *skb) { (void)skb; return 0; }
int skb_csum_hwoffload_help(struct sk_buff *skb, netdev_features_t features)
{ (void)skb; (void)features; return 0; }
int skb_to_sgvec(struct sk_buff *skb, struct scatterlist *sg, int offset, int len)
{ (void)skb; (void)sg; (void)offset; (void)len; return 0; }
void skb_complete_wifi_ack(struct sk_buff *skb, bool acked) { (void)skb; (void)acked; }
struct sk_buff *skb_clone_sk(struct sk_buff *skb) { (void)skb; return NULL; }
/*
 * Fragmented RX skbs.  iwlwifi copies the 802.11 header into the skb head and
 * attaches the rest of the MPDU as one page fragment (see
 * iwl_mvm_create_skb()); with the old empty stub every frame larger than
 * 128 bytes lost its payload, so mac80211 only saw a 32-byte "beacon" and
 * dropped it - which is why scans never produced any results.
 */
void skb_add_rx_frag_netmem(struct sk_buff *skb, int i, netmem_ref netmem,
                            int off, int size, unsigned int truesize)
{
	struct page *page = netmem_to_page(netmem);

	/*
	 * The skb now owns a reference to the page.  iwl_pcie_rx_handle_rb()
	 * drops the driver's reference when the page was stolen, so without
	 * this the page was freed while the skb still pointed at it - it got
	 * recycled, zeroed by the pool, and beacons arrived with a valid header
	 * and all-zero IEs (no SSID, so cfg80211 stored anonymous BSSes).
	 */
	if (page)
		atomic_inc(&page->_refcount);

	skb_fill_netmem_desc(skb, i, netmem, off, size);
	skb->len += size;
	skb->data_len += size;
	skb->truesize += truesize;
}

/*
 * Grow the linear head buffer, keeping the existing linear data and the page
 * fragments.  The old buffer is intentionally leaked (kfree is a no-op in the
 * port); skbs are short-lived.
 */
int pskb_expand_head(struct sk_buff *skb, int nhead, int ntail, gfp_t gfp_mask)
{
	unsigned int linear = skb_headlen(skb);
	unsigned int off = skb->data - skb->head;
	unsigned int new_off, total;
	unsigned char *buf;

	if (nhead < 0 || ntail < 0)
		return -EINVAL;

	new_off = off + (unsigned int)nhead;
	total = new_off + linear + (unsigned int)ntail;

	/*
	 * skb_shinfo(skb) lives at skb->head + skb->end, so the descriptor block
	 * has to move with the data.  Forgetting it dropped all page fragments
	 * (nr_frags became 0), the "linearised" skb then contained just the
	 * 802.11 header plus zeroes, and cfg80211 stored beacons with no SSID.
	 */
	buf = kmalloc(total + sizeof(struct skb_shared_info), gfp_mask);
	if (!buf)
		return -ENOMEM;

	memcpy(buf + new_off, skb->data, linear);
	memcpy(buf + total, skb_shinfo(skb), sizeof(struct skb_shared_info));

	skb->head = buf;
	skb->data = buf + new_off;
	skb->tail = new_off + linear;
	skb->end = total;
	return 0;
}

/*
 * Pull at least @eat bytes of payload into the linear part of the skb,
 * copying them out of the page fragments.  Returns the start of the newly
 * linearised data, or NULL when the memory could not be allocated.
 */
void *__pskb_pull_tail(struct sk_buff *skb, int eat)
{
	unsigned int linear = skb_headlen(skb);
	unsigned int need, room, copied = 0;
	unsigned char *dst;
	int i, nfrags;

	if (eat <= (int)linear)
		return skb->data;

	need = (unsigned int)eat - linear;
	if (need > skb->data_len)
		need = skb->data_len;
	if (need == 0)
		return skb->data;

	room = skb->end - skb->tail;
	if (room < need) {
		if (pskb_expand_head(skb, 0, need - room + 64, GFP_ATOMIC))
			return (void *)0;
		room = skb->end - skb->tail;
	}

	dst = skb->head + skb->tail;
	nfrags = skb_shinfo(skb)->nr_frags;

	for (i = 0; i < nfrags && copied < need; i++) {
		skb_frag_t *frag = &skb_shinfo(skb)->frags[i];
		unsigned int fsz = skb_frag_size(frag);
		unsigned int take;
		unsigned char *src;

		if (fsz == 0)
			continue;
		take = fsz;
		if (take > need - copied)
			take = need - copied;
		src = skb_frag_address(frag);

		{
			extern void klog(const char *fmt, ...);
			static int pull_logs;

			if (pull_logs < 10) {
				pull_logs++;
				klog("PULLTAIL: need=%u copied=%u fsz=%u take=%u src=%p [%02x %02x %02x %02x %02x %02x]\n",
				     need, copied, fsz, take, (void *)src,
				     src[0], src[1], src[2], src[3], src[4], src[5]);
			}
		}

		memcpy(dst + copied, src, take);
		skb_frag_off_add(frag, take);
		skb_frag_size_sub(frag, take);
		copied += take;
	}

	skb->tail += copied;
	skb->data_len -= copied;

	return dst;
}

/*
 * All skb frees funnel through sk_skb_reason_drop() (kfree_skb_reason() in
 * skbuff.h).  It used to be a stub, so every received frame kept its page
 * fragment forever.  Mirror Linux's skb_release_data(): drop the fragment
 * reference with put_page() and let the page allocator decide when the page
 * can be reused - an unconditional free double-frees pages that the driver
 * still owns (which broke the INIT ucode load).
 */
void sk_skb_reason_drop(struct sock *sk, struct sk_buff *skb,
                        enum skb_drop_reason reason)
{
    int i, nfrags;

    (void)sk;
    (void)reason;

    if (!skb)
        return;

    nfrags = skb_shinfo(skb)->nr_frags;
    for (i = 0; i < nfrags; i++)
        __free_pages(skb_frag_page(&skb_shinfo(skb)->frags[i]), 0);
    skb_shinfo(skb)->nr_frags = 0;
    skb->data_len = 0;
}

void skb_trim(struct sk_buff *skb, unsigned int len)
{
	if (skb->len <= len)
		return;

	if (skb->data_len)
		(void)__pskb_pull_tail(skb, skb->data_len);

	if (skb->len > len)
		skb->len = len;
	skb->tail = (unsigned int)(skb->data - skb->head) + len;
}

/*
 * Out-of-line skb primitives.  Linux 6.17 declares skb_put()/skb_push()/
 * skb_pull() as extern functions (net/core/skbuff.c) rather than inlines, so
 * the vendored code calls the symbols; the auto-generated stubs returned NULL
 * without updating tail/len/data, which silently corrupted every packet.
 * Only linear (non-fragmented) skbs are supported here.
 */
void *skb_put(struct sk_buff *skb, unsigned int len)
{
    unsigned char *tmp = skb->head + skb->tail;

    skb->tail += len;
    skb->len += len;
    return tmp;
}

void *skb_push(struct sk_buff *skb, unsigned int len)
{
    skb->data -= len;
    skb->len += len;
    return skb->data;
}

void *skb_pull(struct sk_buff *skb, unsigned int len)
{
    if (len > skb->len)
        return NULL;
    skb->len -= len;
    skb->data += len;
    return skb->data;
}

void skb_queue_tail(struct sk_buff_head *list, struct sk_buff *newsk)
{
    __skb_queue_tail(list, newsk);
}

void skb_queue_head(struct sk_buff_head *list, struct sk_buff *newsk)
{
    __skb_queue_head(list, newsk);
}
