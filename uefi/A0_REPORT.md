# A0 report: Linux wireless stack compile spike

Date: 2026-11-24
Decision: A (Linux cfg80211 + mac80211 + iwlwifi mvm), direct cfg80211 control
(no nl80211/netlink), first target A-open.

## Build environment

- Linux 6.17.3 source, in-tree defconfig.
- Enabled: `CFG80211`, `MAC80211`, `IWLWIFI`, `IWLWIFI_MVM`, `RFKILL`,
  AES/CCM/GCM/CMAC/ARC4/CBC/SHA256.
- Disabled: `MAC80211_MESH`, `MAC80211_DEBUGFS`, `CFG80211_DEBUGFS`,
  `CFG80211_WEXT`, `NL80211_TESTMODE`, `MAC80211_LEDS`,
  `IWLWIFI_DEBUGFS`, `IWLWIFI_DEVICE_TRACING`.
- `make prepare` generated the headers; objtool could not build (missing
  `gelf.h`), but that is only the kernel's stack validator, not needed for the
  compile spike.

## Compile result

Selected station-mode sources (debugfs/mesh/trace/wext/nl80211/of excluded):

| Set | .c objects | result |
|---|---:|---|
| `net/mac80211/*.c` | 39 | 0 errors |
| `net/wireless/*.c` | 26 | 0 errors |
| `iwlwifi/mvm/*.c` | 24 | 0 errors |
| **total** | **89** | **0 errors** |

The only failures when compiling every file were optional/out-of-scope:
- `net/wireless/of.c` (x86 has no DT; excluded)
- `iwlwifi/mvm/vendor-cmd.c` (nl80211 vendor commands; excluded)
- debugfs/mesh files when their configs are off.

So the source tree is *self-consistent* against a Linux config. The remaining
work is the kernel environment, not Linux wireless source errors.

## External symbol surface

Objects were linked with `ld -r` (allowing duplicate module init symbols) and
`nm -u` was taken:

- total unresolved: **1140**
- tracepoint/static-call (`__SCK__`, `__SCT__`, `__tracepoint_`): **537**
- real external symbols: **480**

Breakdown of the 480:

| Group | Count | Notes |
|---|---:|---|
| `iwl_*` | 109 | defined in iwlwifi files not in this subset (pcie, fw, cfg, top-level); resolve by compiling the full driver |
| `cfg80211_*` | 33 | mostly mesh/wext/nl80211-side; station A-open subset needs stubs or inclusion |
| `nl80211_*` | 29 | notification/netlink side; direct-cfg80211 mode must stub them |
| skb/netdev (`skb_*`, `netif_*`, `netdev_*`, `__alloc_skb`, `__dev_queue_xmit`, ...) | ~30 | must be implemented |
| crypto (`crypto_*`, `arc4_*`) | 17 | A-open may not use all; WPA2 will |
| alloc/lock/work/rcu/printk/bitops/jiffies | ~100 | kernel services |
| misc | rest | timers, kobject, tracepoint, etc. |

Conclusion: the platform layer is on the order of **a few hundred symbols**,
not tens of thousands. That is the A1 target.

## Deletions (obvious out-of-scope)

Removed from vendor:

- iwlwifi: `dvm/`, `mld/`, `tests/`, `fw/uefi.c`,
  `mvm/debugfs*.c`, `mvm/led.c`, `mvm/ftm-*.c`, `mvm/vendor-cmd.c`
- mac80211: `debugfs*.c`, `mesh*.c`, `trace.c`
- cfg80211: `debugfs.c`, `mesh.c`, `nl80211.c`, `wext-*.c`, `of.c`, `trace.c`

Current vendor: iwlwifi 180 files, mac80211 73, cfg80211 27.

## Direct cfg80211 path

`cfg80211_connect()` is declared in `net/wireless/core.h` and defined in
`sme.c`; it is not exported to modules, but in a statically linked UEFI build
we can call it directly.

A-open flow:

```
wifi_connect_open(ssid)
  -> cfg80211_connect(rdev, dev, params)
     -> rdev_connect()
        -> mac80211 ieee80211_mgd_auth()
           -> iwl_mvm_hw_ops
```

No nl80211/netlink and no supplicant are needed for an open AP. The 29
`nl80211_*` notification symbols are stubbed (no userspace netlink).

## Next (A1)

1. Define a UEFI `lkpi` for the ~150 kernel-service symbols (skb, netdev,
   workqueue, timers, locks, crypto, printk, jiffies, DMA/PCI already partly
   done).
2. Compile the full iwlwifi (pcie + fw + cfg + top-level) to resolve the 109
   `iwl_*` and measure the remaining external set.
3. Add `nl80211_*` notification stubs and a small `wifi_connect_open()`.
4. Boot A-open only after the link is clean.
