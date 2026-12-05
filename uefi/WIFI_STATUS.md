# iwlwifi / 9560 port status (2026-12-04)

## Architecture

- `migrate-src/` is the untouched upstream v6.17 iwlwifi/mac80211/cfg80211 source.
- `linux-port/` holds whole-file Linux files that were ported as-is:
  - `kernel/dma/mapping.c`, `kernel/dma/direct.c`
  - `mm/dmapool.c`
  - `mm/page_alloc.c` and its internal headers are imported but **not linked**.
- `kernel/drivers/wifi/stack_*` is the adapter/platform layer. It is the only
  place where behaviour differs from upstream Linux.

## Working

- Intel 9560 (`8086:34f0`, sub `0234`, MAC `04:33:c2:0a:39:99`).
- Firmware: `iwlwifi-Qu-c0-jf-b0-77.ucode`, API 77; loaded build `6eaf654b`.
- Probe, firmware ALIVE, full scan, BSS lookup, `cfg80211_connect` work.
- AUTH frame reaches the TX ring: `TX: q=1 len=30 fc=0x00b0`,
  `TXQALLOC: ver=3 sta_mask=0x1 tid=15`, qid 1.
- HCMD queue 0 is consumed (`wr == rd`); all logged HCMDs return 0.

## Blocker

- The dynamic TX queue (qid 1) is never consumed: `wr` advances 1→2→3,
  `rd` stays 0, no TX response, AUTH times out.
- Forced `TX_QUEUE_CFG_ENABLE_QUEUE`, forced `queue_alloc_cmd_ver=0`, and
  different API-77 firmware builds (`f92b5fed`, `2dda880d`, `6eaf654b`) did not
  change this.
- HCMD/scan work because the HCMD sync path polls `iwl_pcie_rx_handle()`
  directly. TX completion needs the IRQ/NAPI path.

## IRQ/NAPI experiment (reverted)

- `use_ict` is 1 for the legacy (non-MSI-X) path; `ict_index` advances, so the
  device does write the DRAM ICT table.
- Unconditional IRQ dispatch made the handler race with HCMD sync polling and
  broke the connect path: AUTH stopped being sent. Pending-only dispatch and
  thread-only dispatch still did not restore AUTH.
- **Current source has been reverted to the pre-experiment adapter**:
  - `minios_device_irq_pending()` gates on `CSR_INT & CSR_INT_MASK`
  - `poll_device()` calls `iwl_pcie_irq_handler()` directly
  - `napi_schedule_prep()` returns true; `napi_complete_done()` is the old
    inline-poll version
  - ICT diagnostics removed from `stack_probe.c` / `stack_scan.c`
- This reverted source has **not been rebuilt/tested** since the revert.

Last known AUTH + `rd=0` images:

- `8852fcb5...` (whole DMA + HCMD/TXQ traces)
- `871a07ed...` (whole DMA)
- `deb40c87...` (forced enable flag; not a clean state)

Last experimental images (AUTH regression):

- `f4192c46...` unconditional IRQ
- `ef0edc67...` CSR/FH/ICT pending gate
- `7a4d12a3...` thread-only dispatch

## Legacy driver removed

`uefi/kernel/drivers/iwl/` (the old hand-written `iwl_*.c` driver and its
private `include/`/`fw_api/` headers) was removed.  `kernel.c` no longer
includes `iwl_drv.h`, `build.sh` no longer compiles or links the legacy
objects and defaults to the ported stack (`STACK=1`).  The target bundle is
`uefi/target/`; its `scripts/build.sh` is a refreshed copy.

## Experimental adapter code still present

These are not source ports and should be removed/ported when resuming:

- `stack_probe.c`: `iwl_trans_send_cmd` trace, `iwl_trans_txq_alloc` trace,
  `iwl_txq_gen2_tx` trace, `iwl_write32` doorbell MAC-access interposer,
  MCC post-scan skip, session-protection skip.
- `build.sh`: corresponding `objcopy --redefine-sym` blocks.
- `stack_wq.c`, `stack_rhashtable.c`, `stack_stubs.c`, and parts of
  `stack_platform_linux.c` are hand-written Linux API replacements, not
  whole-file ports.

## Next analysis targets (no source changes)

1. Confirm the reverted build restores AUTH and `rd=0` (one build/test only).
2. Audit `stack_platform_linux.c` IRQ/NAPI/RX against `net/core/dev.c` and
   `kernel/irq/*`; the HCMD-vs-TX asymmetry points there.
3. Audit `stack_wq.c` (`kernel/workqueue.c` + `kernel/time/timer.c`) and
   `stack_rhashtable.c` (`lib/rhashtable.c`).
4. Audit `kfree()` / `kmem_cache_free()` no-op and fixed-size cache allocation
   in `stack_platform.c`.
5. The faithful P0-2 alternative is the whole `mm/` dependency closure; it is
   large and was intentionally paused.

## Build / run

- Persistent build helper: `uefi/tools/build_stack.sh` (requires `LINUX_INC`).
- Do not put build scripts or source drops in `/tmp`; use the repository.
- Test host: `10.11.146.213` (last known), user `hemin`; IP changes.
- Firmware source: `uefi/build/iwlwifi-Qu-c0-jf-b0-77.ucode` (current
  `6eaf654b`); `mkdisk.sh` embeds it as `WIFI9.UC`.
