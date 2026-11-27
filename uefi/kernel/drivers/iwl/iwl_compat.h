// SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause
// Portions derived from Linux drivers/net/wireless/intel/iwlwifi
// (Copyright (C) Intel Corporation), used under BSD-3-Clause.

/*
 * iwl_compat.h - minimal Linux-kernel type/macro shim for the vendored
 * iwlwifi register and firmware-ABI headers.
 *
 * The headers under include/ and fw_api/ are copied from Linux
 * drivers/net/wireless/intel/iwlwifi (SPDX: GPL-2.0 OR BSD-3-Clause;
 * Copyright Intel).  Only the type names and helper macros they need are
 * provided here; no Linux runtime facilities.
 */
#ifndef MINIOS_IWL_COMPAT_H
#define MINIOS_IWL_COMPAT_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef signed char s8;
typedef short s16;
typedef int s32;
typedef long long s64;
typedef unsigned long long dma_addr_t;
typedef unsigned long size_t;
typedef _Bool bool;

#ifndef true
#define true 1
#define false 0
#endif

typedef signed char __s8;
typedef signed short __s16;
typedef signed int __s32;
typedef u16 __le16;
typedef u32 __le32;
typedef u64 __le64;
typedef u16 __be16;
typedef u32 __be32;

#define __packed        __attribute__((packed))
#define __aligned(x)    __attribute__((aligned(x)))
#define __maybe_unused  __attribute__((unused))
#ifndef __always_inline
#define __always_inline inline __attribute__((always_inline))
#endif

#define BIT(nr)         (1UL << (nr))
#define BITS_PER_LONG   64

#define GENMASK(h, l) \
    (((~0UL) << (l)) & (~0UL >> (BITS_PER_LONG - 1 - (h))))

#define FIELD_PREP(mask, val) \
    (((val) << (__builtin_ctzll(mask))) & (mask))
#define FIELD_GET(mask, val) \
    (((val) & (mask)) >> (__builtin_ctzll(mask)))
#define u32_encode_bits(v, mask) FIELD_PREP(mask, (u32)(v))

#define le16_to_cpu(x)  ((u16)(x))
#define le32_to_cpu(x)  ((u32)(x))
#define le64_to_cpu(x)  ((u64)(x))
#define cpu_to_le16(x)  ((__le16)(x))
#define cpu_to_le32(x)  ((__le32)(x))
#define cpu_to_le64(x)  ((__le64)(x))
#define le16_to_cpup(p) le16_to_cpu(*(const __le16 *)(p))
#define le32_to_cpup(p) le32_to_cpu(*(const __le32 *)(p))

#define lower_32_bits(n) ((u32)(n))
#define upper_32_bits(n) ((u32)(((n) >> 16) >> 16))

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define offsetof(type, member) __builtin_offsetof(type, member)
#define ETH_ALEN 6
#define IEEE80211_MAX_SSID_LEN 32
#define ALIGN(x, a)   (((x) + (a) - 1) & ~((a) - 1))
#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))
#define round_down(x, y) ((x) & ~((y) - 1))

#define BUILD_BUG_ON(c) ((void)0)
#define WARN_ON(c)      ((void)(c))
#define WARN_ON_ONCE(c) ((void)(c))
#define WARN(c, fmt, ...) ((void)(c))
#define likely(x)   (x)
#define unlikely(x) (x)

static inline u32 iwl_ilog2(u32 v)
{
    return (u32)(31 - __builtin_clz(v));
}
#define ilog2 iwl_ilog2

static inline void put_unaligned_le64(u64 v, void *p)
{
    *(u64 *)p = v;
}

#endif /* MINIOS_IWL_COMPAT_H */
