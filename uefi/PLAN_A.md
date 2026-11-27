# Plan A: Linux wireless stack (cfg80211 + mac80211 + iwlwifi mvm)

Decision (2026-11-24): vendor the Linux wireless stack. The UEFI side only
provides platform services; 802.11 and all firmware command construction stay
in upstream code.

## Boundary

```
our IP / net_device layer
        |
cfg80211 + mac80211        (Linux, GPL-2.0-only)
        |  ieee80211_ops
iwlwifi mvm                (Linux, GPL-2.0 OR BSD-3-Clause)
        |  iwl_trans
pcie/gen1_2                (Linux, GPL-2.0 OR BSD-3-Clause)
        |
firmware
```

We do not hand-write MAC/PHY/station/key/scan commands. Those are mvm.

## Current vendor tree

| Component | Files | Lines | Notes |
|---|---:|---:|---|
| `vendor/iwlwifi` | 186 | ~181k | mvm restored; dvm/mld/tests removed |
| `vendor/linux/net/mac80211` | 84 | 89,092 | tests removed |
| `vendor/linux/net/wireless` (cfg80211) | 37 | 53,522 | tests removed |

Unique Linux/net headers referenced by mac80211+cfg80211: **100**.

Licenses: mac80211 and cfg80211 are `GPL-2.0-only`; iwlwifi is
`GPL-2.0 OR BSD-3-Clause`. Linking A makes the Wi-Fi stack GPL.

## Cleanup done

Removed:
- `iwlwifi/dvm`, `iwlwifi/mld`, `iwlwifi/tests`, `iwlwifi/fw/uefi.c`
- `net/mac80211/tests`, `net/wireless/tests`

Kept:
- all mvm, pcie, fw, cfg sources needed by mvm;
- mac80211/cfg80211 station-mode sources.

Pending deletion candidates (only after the compile graph is known):
- cfg80211: `nl80211.c`, `wext-*.c`, `debugfs.c`, `mesh.c`, `ibss.c`,
  `ocb.c`, `pmsr.c`, `ftm.c`, `nan.c` if we use a direct cfg80211 connect API
  instead of netlink;
- mac80211: `mesh.c`, `ocb.c`, `ibss.c`, `tdls.c`, debugfs files, if the
  station-only build tolerates their removal (many ops tables reference them).

## What A actually needs

mac80211/cfg80211 are not standalone libraries. They need a Linux kernel
environment:

1. **networking**: `sk_buff`, `net_device`, `napi_struct`, `netif_*`,
   `skb_queue`, `eth_type_trans`, `dev_kfree_skb`;
2. **scheduling**: workqueue, delayed work, timers, tasklets, RCU;
3. **locking/atomic**: spinlock/mutex/refcount/bitops (single-core can be
   simplified, but semantics must be retained);
4. **crypto**: AES-CCMP, TKIP/RC4, CMAC, AES-CMAC, GHASH, SHA-256 for WPA2;
5. **regulatory**: `regulatory_hint`, world regdomain, cfg80211 reg core;
6. **control path**: `nl80211`/netlink, or a direct cfg80211 API substitute;
7. **misc**: debugfs/trace stubs, module/device model, notifier, rfkill.

The 100 headers mean we cannot simply compile against the UEFI tree; we need
either a configured Linux include tree or a large lkpi shim.

## Hard prerequisite: WPA2 supplicant

mac80211 does MLME (auth/assoc) and key installation, but the **WPA2 4-way
handshake is done by `wpa_supplicant`** (or an equivalent EAPOL state
machine), not by mac80211/mvm.

So "full Wi-Fi" has two sub-scopes:

- **A-open**: open network; cfg80211 connect + mac80211 auth/assoc; no EAPOL.
  This is the right first milestone.
- **A-WPA2**: additionally port `wpa_supplicant` (or implement minimal EAPOL
  4-way + key derivation) on top of nl80211/cfg80211.

## Phases

### A0. Build/dependency spike (1-2 weeks)

- Generate or locate a configured Linux header tree.
- Compile `net/wireless`, `net/mac80211`, `iwlwifi/mvm` as objects against
  Linux headers; record unresolved kernel symbols and required configs.
- Produce the lkpi symbol list for A1.

### A1. Kernel compatibility layer (main work)

- `sk_buff` + `net_device` + NAPI.
- workqueue/timer/RCU/locks.
- DMA/PCI (already partly done for transport).
- debugfs/trace/module/rfkill stubs.
- memory allocator.

### A2. Compile/link the stack

- cfg80211 core + mac80211 station path + mvm + transport.
- Delete/park unused mesh/ibss/ocb/wext/nl80211 code only after link graph is
  stable.

### A3. Boot and register wiphy

- iwlwifi probe, firmware load, `ieee80211_alloc_hw`, `ieee80211_register_hw`.
- Verify `wiphy`/`net_device` creation and firmware ALIVE.

### A4. Connect

- A-open: call cfg80211 connect directly (or nl80211) to a known AP.
- A-WPA2: supplicant/EAPOL.

### A5. IP path

- net_device TX/RX to our IP stack.

## Risks

- **Size**: ~324k lines of upstream plus a kernel shim; this is a multi-month
  port, not a driver patch.
- **GPL**: mac80211/cfg80211 force GPL on the Wi-Fi stack.
- **IRQ/NAPI**: current Mini-OS polls with interrupts off; mac80211/NAPI expect
  deferred RX. A polled NAPI adaptation is required.
- **netlink/supplicant**: full userspace control is another subsystem.
- **crypto**: WPA2 needs a real crypto implementation.

## Decisions needed before A0

1. **Control path**: port nl80211/netlink, or expose a direct cfg80211 connect
   API and delete `nl80211.c`/`wext-*`?
2. **First target**: open AP (A-open) or WPA2 (adds supplicant)?
3. **GPL acceptance**: confirm the Wi-Fi stack may be GPL-2.0-only.

Current state: `VENDOR=1 ./build.sh` still builds the transport-only kernel
(`KERNEL.BIN` 293108 bytes). No mac80211/cfg80211 compile has been attempted.
