# Mini-OS UEFI platform bring-up

This branch (`wifi-bringup`) is now a **platform-only** UEFI kernel.  All
hand-written Intel iwlwifi driver code was removed; Wi-Fi will be rebuilt from
a vendored Linux `iwlwifi` tree instead of a partial port.

## What the kernel does

- boots from UEFI through `ExitBootServices` into 64-bit long mode;
- prints CPU, memory-map, framebuffer and PCI topology;
- locates the target 9560/34F0 function and dumps BARs, MSI/MSI-X and
  PCIe capabilities;
- runs Local APIC / MSI-X, page allocator, DMA and ACPI probes;
- halts after saving its log to the UEFI variable `MiniOSLog`.

There is currently **no Wi-Fi driver**: no firmware download, no host command
queue and no 802.11 code.  The loader still accepts an optional firmware blob
(`WIFI9.UC`) only because the platform probe prints its header.

## Build and run

```sh
cd uefi
./build.sh
./mkdisk.sh          # creates a 64 MiB FAT image with BOOTX64.EFI/KERNEL.BIN
./run_qemu.sh        # OVMF smoke test; no 34F0 device
```

Outputs:

```text
uefi/build/BOOTX64.EFI
uefi/build/KERNEL.BIN
uefi/build/minios-uefi.img
```

The flat kernel is linked at `0x100000`; the loader copies it below 4 GiB and
passes `BootInfo` (memory map, ACPI RSDP, framebuffer, optional firmware).

## Expected QEMU output (no Wi-Fi device)

```text
--- PCI/firmware probe ---
PCI: ...
--- BAR/MMIO probe ---
...
--- IRQ/APIC/MSI-X probe ---
...
[ platform probe done - SYSTEM HALTED ]
UEFI log: SetVariable status=0x0 len=...
```

## Source layout

```text
uefi/boot/            UEFI loader, handoff, disk/firmware loading
uefi/kernel/arch/     IDT, APIC, PIT delay
uefi/kernel/bus/      PCI config-space scan
uefi/kernel/mm/       memory map, MMIO, page and DMA allocators
uefi/kernel/acpi/     RSDP/RSDT/XSDT, MADT, MCFG
uefi/kernel/lib/      logging / UEFI variable persistence
uefi/kernel/selftest/ MMIO, IRQ/MSI-X, allocator self-tests
uefi/kernel/kernel.c  platform probe sequence
```

`DEVICE_INTEL9560.md` records the target hardware/firmware baseline.
`PORT_IWLWIFI.md` and `PLAN_INTEL9560.md` are historical notes from the removed
hand-written driver and are not part of the current kernel build.
