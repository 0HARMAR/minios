# iwlwifi vendor spike (option C)

> **状态（2026-11-27）：已移除。** `kernel/drivers/iwl_vendor/`（lkpi 及其 41 个
> stub 头）和 `build.sh` 的 `VENDOR=1` 分支已删除。这条线只到
> `iwl_trans_pcie_start_hw()`，后续被 Plan A 全栈（`STACK=1`）取代。
> 本文保留作为历史记录。

Goal: replace the hand-written transport with vendor Linux `pcie/gen1_2` + `fw`
code, keeping our own minimal 802.11 state machine.

Source: `/home/harmar/linux-6.17.3/drivers/net/wireless/intel/iwlwifi`
(Linux 6.17.3), copied verbatim to `uefi/vendor/iwlwifi/` (281 files, 5.7 MB).
`pcie/` and `fw/` are `GPL-2.0 OR BSD-3-Clause`, so the BSD option is kept.

## Spike setup

- `vendor/lkpi/lkpi.h`: ~285 lines of Linux types/macros/stubs.
- `vendor/lkpi/linux/*.h`, `vendor/lkpi/net/*.h`: 41 generated stubs.
- `vendor/lkpi/kunit/visibility.h`, `linux/tracepoint.h`: stubs.
- `vendor/iwlwifi/iwl-devtrace.h`: replaced by no-op trace macros (trace is
  not a hardware contract).

Build probe:

```
gcc -fsyntax-only -std=gnu11 -D__KERNEL__ \
    -I lkpi -I iwlwifi -I iwlwifi/fw/api -I iwlwifi/pcie -I iwlwifi/pcie/gen1_2 \
    iwlwifi/pcie/gen1_2/trans.c
```

## Results (2026-11-23)

Header-only TU (`iwl-trans.h` + `pcie/gen1_2/internal.h`): **0 errors**.

Source files:

| file | errors |
|---|---:|
| `pcie/gen1_2/trans.c` | 32 |
| `pcie/gen1_2/rx.c` | 31 |
| `pcie/gen1_2/tx.c` | 17 |
| `pcie/gen1_2/tx-gen2.c` | 8 |
| `pcie/gen1_2/trans-gen2.c` | 1 |
| `pcie/ctxt-info.c` | 0 |
| `pcie/ctxt-info-v2.c` | 0 |

Remaining error groups:

1. mac80211/cfg80211 types: `ieee80211_supported_band`, `ieee80211_channel`,
   `wireless_dev` fields, `ieee80211_tx_info`.
2. skb/TSO/TCP helpers: `skb_shinfo`, frags, `tcp_hdr`, `ipv6_hdr`,
   `skb_checksum_help`, `skb_copy_bits`.
3. PCI/DMA: `pci_power_t` constants, `pci_read_config_*`, `pci_enable_msix_range`,
   `dma_pool_*`, `dma_alloc_coherent` attributes.
4. NAPI/IRQ: `request_irq`, `free_irq`, `napi_gro_receive`, `netif_receive_skb`.
5. misc: `debugfs`, `jiffies`, `ilog2`, `sysfs`.

The error count is shrinking quickly (171 -> 89 after adding ~150 lines of
types/macros), i.e. the *compile-only* surface is tractable. The hard part is
not the headers: it is replacing stubs with real DMA/IRQ/NAPI/skb behaviour.

## Phase 1 result: compile-only (done)

`vendor/build-spike.sh` now passes for 13 selected files:

```
pcie/gen1_2/{trans,trans-gen2,rx,tx,tx-gen2}.c
pcie/ctxt-info{,-v2}.c
fw/{img,init,paging,smem,notif-wait,dump}.c
TOTAL errors=0
```

All 13 also compile to objects (`gcc -c`), so this is beyond `-fsyntax-only`.
Caveat: the lkpi functions are stubs; this proves the *source surface* is
bounded, not that the transport runs.

Not in the phase-1 set (optional, not needed for the transport):
`pcie/drv.c`, `pcie/utils.c`, `fw/dbg.c`, `fw/acpi.c`, `fw/regulatory.c`,
`fw/pnvm.c`, `fw/uefi.c`.

## What the vendor transport still expects

`pcie/gen1_2/trans.c` is written against:

- `struct iwl_trans` / `struct iwl_trans_ops` (`iwl-trans.h`);
- an `iwl_op_mode` for RX dispatch (`trans->op_mode->ops->rx`);
- `struct iwl_fw` / `iwl_fw_runtime` from `fw/`;
- PCI device + BAR mapping + MSI-X/legacy IRQ;
- DMA coherent/pool + streaming map (our platform is identity-mapped);
- NAPI poll for RX;
- skb allocation/free for command responses and RX/TX.

## Phased plan

### Phase 1: compile-only lkpi (1-2 days)

- add remaining mac80211/skb/PCI/NAPI declarations until all selected
  `pcie/gen1_2/*.c` + `fw/{img,init,paging,smem}.c` compile with 0 errors;
- no behaviour, no target boot.

### Phase 2: runtime lkpi (main work)

- `dma_alloc_coherent` / `dma_map_single`: identity map below 4 GiB (reuse
  `dma_alloc` from the current Mini-OS driver);
- MMIO: `readl/writel`, `ioremap`, BAR0 from PCI;
- PCI: config space, MSI-X/legacy cause bits (polled IRQ is enough initially);
- NAPI: call `trans->op_mode->ops->rx` from our poll loop;
- skb: simple linear buffer allocator;
- workqueue/timer: polled, no preemption (single core, IRQ off);
- debugfs/trace: no-ops.

### Phase 3: wire the transport

- build `struct iwl_trans` via `iwl_trans_pci_alloc()` (or the gen2 variant);
- replace `iwl_pci.c` start_hw/start_fw with `trans->ops->start_hw/start_fw`;
- keep our `iwl_fw.c` TLV parsing or vendor `fw/img.c`;
- provide a tiny `iwl_op_mode` that forwards RX to our scan/802.11 code.

### Phase 4: keep the 802.11 state machine

- MAC/PHY/binding/scan commands remain our code (they are small and already
  verified against Linux);
- transport, queues, DMA, firmware load become vendor code.

## Risks

- `trans.c` is 4.3k lines and assumes Linux IRQ/NAPI semantics; polling
  adaptation needs care around `napi_schedule` and `trans_pcie->is_down`.
- `iwl_op_mode` interface is mac80211-shaped; the shim must provide RX/TX
  callbacks without pulling mac80211.
- MSI-X vs legacy: current driver uses INTx cause bits; vendor code supports
  both, but `pcie/gen1_2` MSI-X path needs a real vector allocator or a
  disabled-MSI-X path.
- The vendor tree is 5.7 MB; do not commit it blindly. Keep a copy script and
  a pinned Linux version.

## Current state

- `uefi/vendor/iwlwifi/`: vendored upstream tree (untracked, 5.7 MB).
- `uefi/vendor/lkpi/`: compile-only shim (~380 lines + stubs).
- `uefi/vendor/build-spike.sh`: 13-file compile matrix, currently 0 errors.
- Existing `uefi/kernel/drivers/iwl/` driver untouched.
- No target image built from vendor code yet.

Next: Phase 2 replaces the stubs with UEFI-backed implementations (DMA, MMIO,
PCI config, polled IRQ/NAPI, skb), then Phase 3 wires `struct iwl_trans`.


## Phase 2 progress: kernel build + start_hw entry

- `kernel/drivers/iwl_vendor/`: runtime lkpi (`lkpi.h`, `lkpi.c`), entry
  (`iwl_vendor_probe.c`).
- `build.sh` supports `VENDOR=1`:
  - excludes the hand-written `drivers/iwl` objects;
  - compiles the vendored transport/fw/config with `-ffunction-sections`;
  - links `iwl_vendor_probe()` from `kernel.c`.
- Default build (`./build.sh`) is unchanged.
- Vendor image links: `KERNEL.BIN` ~293 KB.

Entry path: `pci_find_9560_bdf()` -> `pci_lookup_9560()` -> `mmio_map()` ->
`iwl_trans_pcie_alloc()` -> `iwl_trans_pcie_start_hw()`.

This is still a bring-up probe: firmware load, op-mode and RX/TX are not
started. lkpi functions not on the start_hw path are stubs.
