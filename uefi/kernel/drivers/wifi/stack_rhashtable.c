/*
 * stack_rhashtable.c - the rhashtable subset mac80211/cfg80211 need.
 *
 * The auto-generated stubs left tables uninitialised: mac80211's
 * local->sta_hash had a garbage bucket pointer, and the first received frame
 * made ieee80211_find_sta_by_ifaddr() walk that garbage chain and take a #GP.
 * Linux builds these tables with lib/rhashtable.c; the port only needs the
 * init/free/lookup half of it, because nothing is inserted before association.
 */
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/rhashtable.h>
#include <linux/jhash.h>

int rhashtable_init_noprof(struct rhashtable *ht,
                           const struct rhashtable_params *params)
{
    struct bucket_table *tbl;
    unsigned int size = 64;

    if (!ht || !params)
        return -EINVAL;

    /* No auto-shrink/grow: size the single table from the caller's hint. */
    while (size < params->min_size && size < (1u << 16))
        size <<= 1;

    tbl = kzalloc(struct_size(tbl, buckets, size), GFP_KERNEL);
    if (!tbl)
        return -ENOMEM;

    tbl->size = size;
    tbl->nest = 0;
    tbl->hash_rnd = 0x9e3779b9u;
    INIT_LIST_HEAD(&tbl->walkers);

    ht->tbl = tbl;
    ht->key_len = params->key_len;
    ht->p = *params;
    /*
     * Linux's rhashtable_init() installs a default hash function.  Without
     * it the (non-constant-propagated) hash path in the inline helpers
     * calls ht->p.hashfn == NULL - that is the #GP at rip=0x2 seen when
     * mac80211 inserted the AP station into local->sta_hash.
     */
    if (!ht->p.hashfn)
        ht->p.hashfn = jhash;
    ht->rhlist = false;
    ht->max_elems = 1u << 30;
    atomic_set(&ht->nelems, 0);
    return 0;
}

int rhltable_init_noprof(struct rhltable *hlt,
                         const struct rhashtable_params *params)
{
    int ret = rhashtable_init_noprof(&hlt->ht, params);

    if (!ret)
        hlt->ht.rhlist = true;
    return ret;
}

struct rhash_lock_head __rcu **rht_bucket_nested(const struct bucket_table *tbl,
                                                 unsigned int hash)
{
    return &tbl->buckets[hash & (tbl->size - 1)];
}

struct rhash_lock_head __rcu **rht_bucket_nested_insert(struct rhashtable *ht,
                                                        struct bucket_table *tbl,
                                                        unsigned int hash)
{
    (void)ht;
    return &tbl->buckets[hash & (tbl->size - 1)];
}

struct rhash_lock_head __rcu **__rht_bucket_nested(const struct bucket_table *tbl,
                                                   unsigned int hash)
{
    return &tbl->buckets[hash & (tbl->size - 1)];
}

void rhashtable_free_and_destroy(struct rhashtable *ht,
                                 void (*free_fn)(void *ptr, void *arg),
                                 void *arg)
{
    struct bucket_table *tbl = ht->tbl;

    (void)free_fn;
    (void)arg;
    if (tbl) {
        ht->tbl = (struct bucket_table *)0;
        kfree(tbl);
    }
}
