# A1 report: full iwlwifi compile + platform symbol surface

Date: 2026-11-24
Scope: A (Linux cfg80211 + mac80211 + iwlwifi mvm), direct cfg80211 control,
A-open.

## Full iwlwifi compile

Compiled with Linux 6.17.3 headers and the A config:

- top-level: `iwl-debug.c`, `iwl-dbg-tlv.c`, `iwl-drv.c`, `iwl-io.c`,
  `iwl-nvm-parse.c`, `iwl-nvm-utils.c`, `iwl-phy-db.c`, `iwl-trans.c`,
  `iwl-utils.c`
- `pcie/*.c` and `pcie/gen1_2/*.c`
- `fw/*.c` (acpi, dbg, dump, img, init, notif-wait, paging, pnvm,
  regulatory, rs, smem)
- `cfg/*.c`
- `mvm/*.c` (debugfs/led/ftm/vendor-cmd excluded)

Result: **47 objects, 0 errors**.

## Full stack external symbols

Linked with the 89 mac80211/cfg80211/mvm objects from A0:

- total unresolved: 1156
- tracepoint/static-call: 661
- **real external: 495**
- `ieee80211_*`: 0 (all internal references resolved)
- `iwl_*` left: 30
  - 11 FTM functions (excluded feature)
  - 19 `iwl_uefi_get_*` / UEFI table loaders (stub for A-open)

Breakdown of the 495:

| Group | Count | A1 action |
|---|---:|---|
| `iwl_*` | 30 | FTM/UEFI table stubs (or compile fw/uefi.c later) |
| `cfg80211_*` | 33 | notification paths (mesh/wext/nl80211); no-op stubs |
| `nl80211_*` | 29 | direct-cfg80211 mode: no-op stubs |
| `skb_*` / `netdev_*` / `netif_*` | ~30 | real implementation |
| `crypto_*` / `arc4_*` | 17 | stubs for A-open; real for WPA2 |
| `pci_*` | 22 | extend existing PCI layer |
| `dma_*` | 10 | extend existing DMA layer |
| locks/workqueue/timer/rcu/printk/jiffies/bitops | ~100 | real/simple |
| alloc/kmem/vmalloc/bitmap | ~15 | real |
| misc | rest | kobject, trace, etc. |

The complete machine-readable checklist is `A1_SYMBOLS.txt` (495 lines).

## A1 implementation order

1. **Trivial kernel services**: printk -> klog, jiffies, bitops, atomic,
   spinlock/mutex/rcu no-ops (single core).
2. **Memory**: kmalloc/kfree/kvmalloc/vmalloc/bitmap.
3. **skb**: linear alloc/free, put/pull/trim, queue, checksum stubs.
4. **netdev**: dummy net_device, priv, carrier, NAPI poll.
5. **workqueue/timer**: polled single-thread queue.
6. **PCI/DMA**: complete the transport layer's needs.
7. **cfg80211/nl80211**: no-op notification stubs.
8. **crypto**: stubs for A-open, real later.
9. Compile/link the full stack into the UEFI kernel.

## A-open policy

Scanning is automatic once cfg80211/mac80211 is running. Association is not:
the host must choose a BSS. Two policies:

- **auto**: pick the strongest open BSS from scan results;
- **fixed**: connect to a known SSID.

The stack will expose `wifi_scan()` and `wifi_connect_open(ssid_or_auto)`; no
SSID is required if auto mode is used.


## A1 build environment (started)

- Vendored Linux header tree: `vendor/linux-headers` (1011 headers, 12 MB),
  collected from the actual compile dependencies, not the whole `include/`.
- Self-contained compile test: `vendor/linux/net/mac80211/main.c` with
  `-nostdinc -I vendor/linux-headers/... -D__KERNEL__ -DMODULE -O2`:
  **0 errors**.
- UEFI flags work if `-O2` is used; `-O0` trips an x86 `WARN_ON` inline-asm
  constraint in `arch/x86/include/asm/bug.h` (kernel is normally built -O2).
- Tracepoint/static-call symbols are removed by `kernel/drivers/wifi/trace_off.h`
  (`#undef CONFIG_TRACEPOINTS` etc. after autoconf).
- A-open target SSID placeholder: `kernel/drivers/wifi/wifi_config.h`
  (`WIFI_TARGET_SSID "realme"`, auto fallback enabled).

Next: stack build harness and the lkpi core (skb/netdev/workqueue/timer/RCU/
printk/bitops), then link the full object set.


## A1 stack build (started)

- Vendored headers: `vendor/linux-headers` (1078 headers, 14 MB).
- Compiled with UEFI flags (`-O2`, `-ffreestanding`, `-nostdinc`,
  `-mcmodel=small`, no `MODULE`): **134 objects**.
  - mac80211/cfg80211/mvm + full iwlwifi (pcie/fw/cfg/top-level).
  - MLD files included; FTM files are absent and stubbed.
- Cross-link (`ld -r`) external symbols: **493**
  - 30 iwl: 11 FTM + 19 `iwl_uefi_get_*` table loaders.
  - 463 other external symbols.
- Generated `kernel/drivers/wifi/stack_stubs.c` (479 weak stubs).
- After stubs, only **20** unresolved symbols remain:
  - libc-ish: `memcpy`, `memset`, `strcmp`, `strcpy`, `strncmp`, `strlen`,
    `bsearch`;
  - data: `jiffies`, `__per_cpu_offset`, `__cpu_online_mask`,
    `__cpu_possible_mask`, `__preempt_count`, `_ctype`, `system_unbound_wq`;
  - static calls: `__SCK__/__SCT__` for `cond_resched`, `might_resched`,
    `preempt_schedule`.
- This proves the stack has no hidden dependencies beyond the 493-symbol
  surface.

The full checklist is `A1_STACK_SYMBOLS.txt`.

Next: replace weak stubs in priority order (skb/netdev, workqueue/timer, RCU,
locks, printk, bitops, PCI/DMA, crypto), then link into `KERNEL.BIN`.

## A1 firmware/probe glue (round 1)

- Added `stack_fw.c`: `request_firmware_nowait()` returns the BootInfo
  `WIFI9.UC` blob synchronously and invokes the iwlwifi callback.
- Added `stack_probe.c`: PCI device + BAR0 + `iwl_trans_pcie_alloc()` +
  `iwl_trans_pcie_start_hw()` + `iwl_mvm_init()` + `iwl_drv_start()`.
- Exposed `iwl_trans_pcie_alloc()` and `iwl_mvm_init()` (removed `static`).
- Added Linux-typed platform layer `stack_platform_linux.c`:
  PCI config, DMA alloc/map, dma-pool, netdev alloc, workqueue, completion,
  timers, IRQ stubs.
- `STACK=1` links the full probe path into `KERNEL.BIN` (1,341,980 bytes).

Not yet runtime-complete: skb/netdev/wiphy registration still rely on weak
stubs, so firmware ALIVE/scan is not expected yet.

## Host firmware-parse harness (round 2)

- Added a host fake-hardware harness (`/tmp`, not part of the image) that
  exercises `request_firmware_nowait()`, `iwl_drv_start()` and the TLV parser.
- Key fixes found by the harness:
  - `__kmalloc_cache_noprof` argument order was wrong
    (`(cache, flags, size)`), which made `kzalloc` return NULL for `pieces`;
  - added `krealloc_noprof` with allocation headers;
  - added `vmalloc_noprof`, `kmemdup_noprof`, `kvmemdup`;
  - removed the real `iwl-dbg-tlv.c` from the link (stubbed) because debug TLV
    state is not initialized yet.
- Result: TLV parse reaches `err=0` and `FW: ucode allocated`; the stack can
  allocate the runtime image sections from `WIFI9.UC`.
- `iwl_drv_start()` returns a driver object with `iwl_mvm_init()` registered.

Still missing: real skb/netdev/workqueue, wiphy/mac80211 registration, and
mvm start (which needs real hardware). The current `KERNEL.BIN` is 1,337,884
bytes and links, but has not been booted.

## Host mvm-start harness (round 3)

- `ieee80211_alloc_hw()` now succeeds; `wiphy_new_nm()` fixed by implementing
  `rfkill_alloc()`.
- `iwl_op_mode_mvm_start()` reaches `iwl_mvm_start_get_nvm()`; the first
  firmware command (NVM_GET_INFO) times out on fake hardware (`-110`), as
  expected.
- Implemented synchronous NAPI: `netif_napi_add_weight_locked()` stores the
  poll function, `__napi_schedule()` calls it immediately.
- Added a polled sync-command wait in `tx.c`: while waiting for
  `STATUS_SYNC_HCMD_ACTIVE`, call `iwl_pcie_irq_handler(0, trans)` and sleep
  1 ms. With real hardware this delivers command responses without IRQs.
- Target `KERNEL.BIN` still links (1,337,884 bytes), not booted.

## Runtime services (round 4)

- Added `stack_skb.c`: linear `sk_buff` allocation, copy/clone, queue,
  `skb_copy_bits`, checksum/offload stubs. Inline helpers (skb_put/pull/...)
  come from the kernel headers.
- Added `stack_wq.c`: synchronous workqueue execution, delayed work, timers
  (no-op), `system_wq`.
- Fixed platform duplicates; `KERNEL.BIN` links at 1,337,884 bytes.
- Host harness: `ieee80211_alloc_hw` succeeds, mvm start reaches
  `iwl_mvm_start_get_nvm()`; the NVM command still times out on fake hardware.
- Still not ready for the target test: wiphy/mac80211 registration and the
  scan/connect control path are not wired yet.
