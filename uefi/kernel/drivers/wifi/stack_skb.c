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
    if (offset < 0 || len < 0 || offset + len > skb->len)
        return -EFAULT;
    memcpy(to, skb->data + offset, len);
    return 0;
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
void skb_add_rx_frag_netmem(struct sk_buff *skb, int i, netmem_ref netmem,
                            int off, int size, unsigned int truesize)
{ (void)skb; (void)i; (void)netmem; (void)off; (void)size; (void)truesize; }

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
