# iwlwifi port layer

This directory is the A+B port of the Linux `iwlwifi` gen2 Qu path.
It is intentionally separate from the bring-up driver in the parent
directory: the parent files are the experiment log, not the port.

Rules:

- Port from Linux source, do not invent register sequences.
- Keep the Linux structure/field names and function order where practical.
- Every Linux-specific primitive must go through a small shim declared in
  `iwl_port.h`.
- No Bluetooth, AP, P2P, 802.11ax, power management or debugfs.
- Target: `8086:34f0` + `8086:0234`, Qu C0 MAC, JF RF, firmware
  `iwlwifi-Qu-c0-jf-b0-77.ucode`.

Source mapping and milestones are in `PORT_IWLWIFI.md` at the repo root.

Planned files:

```text
iwl_port.h       Linux-compatible types, constants and shim API
iwl_port_pci.c   probe, BAR, APM and reset
iwl_port_ctxt.c  context-info, firmware DRAM sections
iwl_port_rx.c    RFH RX queue
iwl_port_tx.c    TFD queue and host-command enqueue
iwl_port_cmd.c   command/notification layer (phase B)
iwl_port_scan.c  scan subset (phase B)
```

The first milestone is A1/A2: firmware boot plus a real NVM response.
