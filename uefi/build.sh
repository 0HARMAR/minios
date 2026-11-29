#!/usr/bin/env bash
#
# build.sh - build the UEFI loader and the 64-bit kernel.
#
# Outputs:
#   uefi/build/BOOTX64.EFI   PE32+ EFI application
#   uefi/build/KERNEL.BIN    flat binary linked at 0x100000
#
# Requirements: gcc, binutils (ld, objcopy, nm).  No gnu-efi or EDK2 needed.

set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD="$HERE/build"
STACK="${STACK:-0}"

CC="${CC:-gcc}"
LD="${LD:-ld}"
OBJCOPY="${OBJCOPY:-objcopy}"
NM="${NM:-nm}"
TRUNCATE="${TRUNCATE:-truncate}"

if [ "${1:-}" = "clean" ]; then
    if [ -n "${BUILD}" ] && [ "${BUILD}" != "/" ]; then
        rm -rf -- "${BUILD:?}"
    fi
    echo "cleaned ${BUILD}"
    exit 0
fi

CFLAGS=(
    -O2
    -ffreestanding
    -fno-stack-protector
    -fno-pic
    -fno-pie
    -mno-red-zone
    -mgeneral-regs-only
    -fno-asynchronous-unwind-tables
    -fno-unwind-tables
    -fno-builtin
    -Wall
    -Wextra
)

INCLUDES=(
    -I"$HERE/boot" -I"$HERE/include" -I"$HERE/common" -I"$HERE/kernel"
    -I"$HERE/kernel/arch" -I"$HERE/kernel/bus"
    -I"$HERE/kernel/lib" -I"$HERE/kernel/mm" -I"$HERE/kernel/acpi"
    -I"$HERE/kernel/selftest"
    -I"$HERE/kernel/drivers/iwl" -I"$HERE/kernel/drivers/iwl/include"
    -I"$HERE/kernel/drivers/iwl/fw_api"
)

if [ "$STACK" = "1" ]; then
    CFLAGS+=(-DIWL_STACK)
    INCLUDES+=(-I"$HERE/kernel/drivers/wifi")
fi

mkdir -p "$BUILD"

compile_common() {
    local src="$1" obj="$2"
    "$CC" "${CFLAGS[@]}" "${INCLUDES[@]}" -c "$src" -o "$obj"
}

compile_kernel() {
    local src="$1" obj="$2"
    "$CC" "${CFLAGS[@]}" "${INCLUDES[@]}" -mcmodel=small \
        -c "$src" -o "$obj"
}

echo "[1/7] compiling shared runtime"
compile_common "$HERE/common/format.c" "$BUILD/format.o"
compile_common "$HERE/common/string.c" "$BUILD/string.o"
compile_common "$HERE/common/serial.c" "$BUILD/serial.o"

echo "[2/7] compiling UEFI loader"
"$CC" -c "$HERE/boot/handoff.S" -o "$BUILD/handoff.o"
"$CC" "${CFLAGS[@]}" "${INCLUDES[@]}" -fshort-wchar \
    -c "$HERE/boot/bootx64.c" -o "$BUILD/bootx64.o"

echo "[3/7] linking BOOTX64.EFI"
"$LD" -mi386pep --subsystem 10 --image-base 0x10000000 -e efi_main \
    -T "$HERE/boot/boot.lds" -o "$BUILD/BOOTX64.EFI" \
    "$BUILD/bootx64.o" "$BUILD/handoff.o" \
    "$BUILD/format.o" "$BUILD/string.o" "$BUILD/serial.o"

echo "[4/7] generating ISR stubs"
python3 "$HERE/tools/gen_isr.py" > "$BUILD/isr_gen.S"
"$CC" -c "$BUILD/isr_gen.S" -o "$BUILD/isr_gen.o"

echo "[5/7] compiling kernel"
"$CC" -c "$HERE/kernel/start.S" -o "$BUILD/start.o"
compile_kernel "$HERE/kernel/kernel.c" "$BUILD/kernel.o"
compile_kernel "$HERE/kernel/mm/memmap.c" "$BUILD/memmap.o"
compile_kernel "$HERE/kernel/bus/pci.c" "$BUILD/pci.o"
compile_kernel "$HERE/kernel/lib/uefi_log.c" "$BUILD/uefi_log.o"
compile_kernel "$HERE/kernel/mm/mmio.c" "$BUILD/mmio.o"
compile_kernel "$HERE/kernel/selftest/mmio_probe.c" "$BUILD/mmio_probe.o"
compile_kernel "$HERE/kernel/arch/idt.c" "$BUILD/idt.o"
compile_kernel "$HERE/kernel/arch/apic.c" "$BUILD/apic.o"
compile_kernel "$HERE/kernel/arch/delay.c" "$BUILD/delay.o"
compile_kernel "$HERE/kernel/arch/watchdog.c" "$BUILD/watchdog.o"
compile_kernel "$HERE/kernel/selftest/irq_probe.c" "$BUILD/irq_probe.o"
compile_kernel "$HERE/kernel/mm/page.c" "$BUILD/page.o"
compile_kernel "$HERE/kernel/mm/dma.c" "$BUILD/dma.o"
compile_kernel "$HERE/kernel/selftest/mem_selftest.c" "$BUILD/mem_selftest.o"
compile_kernel "$HERE/kernel/acpi/acpi.c" "$BUILD/acpi.o"
if [ "$STACK" = "1" ]; then
    compile_kernel "$HERE/kernel/drivers/wifi/wifi_entry.c" "$BUILD/wifi_entry.o"
    # The vendored Linux objects in build/stack are prebuilt, but the glue in
    # kernel/drivers/wifi is ours: rebuild it on every build, otherwise a
    # source change silently links against a stale object.
    mkdir -p "$BUILD/stack"
    for src in stack_fw stack_platform stack_platform_linux stack_probe \
               stack_rhashtable stack_scan stack_skb stack_stubs stack_wq; do
        bash "$HERE/tools/cc_stack_obj.sh" \
            "$HERE/kernel/drivers/wifi/$src.c" "$BUILD/stack/$src.o" wifi \
            -I"$HERE/kernel/drivers/wifi" \
            -I"$HERE/vendor/linux/net/wireless" \
            -I"$HERE/vendor/linux/net/mac80211"
    done
else
    compile_kernel "$HERE/kernel/drivers/iwl/iwl_cfg.c" "$BUILD/iwl_cfg.o"
    compile_kernel "$HERE/kernel/drivers/iwl/iwl_fw.c" "$BUILD/iwl_fw.o"
    compile_kernel "$HERE/kernel/drivers/iwl/iwl_ctxt.c" "$BUILD/iwl_ctxt.o"
    compile_kernel "$HERE/kernel/drivers/iwl/iwl_rx.c" "$BUILD/iwl_rx.o"
    compile_kernel "$HERE/kernel/drivers/iwl/iwl_tx.c" "$BUILD/iwl_tx.o"
    compile_kernel "$HERE/kernel/drivers/iwl/iwl_pci.c" "$BUILD/iwl_pci.o"
    compile_kernel "$HERE/kernel/drivers/iwl/iwl_cmd.c" "$BUILD/iwl_cmd.o"
    compile_kernel "$HERE/kernel/drivers/iwl/iwl_scan.c" "$BUILD/iwl_scan.o"
    compile_kernel "$HERE/kernel/drivers/iwl/iwl_probe.c" "$BUILD/iwl_probe.o"
fi

echo "[6/7] linking KERNEL.ELF"
# The flat-binary kernel has a single RWX load segment by design; there is no
# ELF program header to express per-section permissions.
"$LD" -T "$HERE/kernel/kernel.lds" --no-warn-rwx-segments \
    -o "$BUILD/KERNEL.ELF" \
    "$BUILD/start.o" "$BUILD/kernel.o" "$BUILD/memmap.o" \
    "$BUILD/pci.o" "$BUILD/uefi_log.o" \
    "$BUILD/mmio.o" "$BUILD/mmio_probe.o" \
    "$BUILD/isr_gen.o" "$BUILD/idt.o" "$BUILD/apic.o" "$BUILD/delay.o" "$BUILD/watchdog.o" \
    "$BUILD/irq_probe.o" \
    "$BUILD/page.o" "$BUILD/dma.o" "$BUILD/mem_selftest.o" \
    "$BUILD/acpi.o" \
    $(if [ "$STACK" = "1" ]; then echo "$BUILD/wifi_entry.o $BUILD"/stack/*.o; else echo "$BUILD/iwl_cfg.o $BUILD/iwl_fw.o $BUILD/iwl_ctxt.o $BUILD/iwl_rx.o $BUILD/iwl_tx.o $BUILD/iwl_pci.o $BUILD/iwl_cmd.o $BUILD/iwl_scan.o $BUILD/iwl_probe.o"; fi) \
    "$BUILD/format.o" "$BUILD/string.o" "$BUILD/serial.o"

echo "[7/7] creating KERNEL.BIN"
"$OBJCOPY" -O binary "$BUILD/KERNEL.ELF" "$BUILD/KERNEL.BIN"
KERNEL_END="$("$NM" -n "$BUILD/KERNEL.ELF" | awk '$3 == "_end" { print $1 }')"
if [ -z "$KERNEL_END" ]; then
    echo "error: _end symbol missing from KERNEL.ELF" >&2
    exit 1
fi
KERNEL_SIZE=$((16#${KERNEL_END} - 0x100000))
if [ "$KERNEL_SIZE" -le 0 ] || [ "$KERNEL_SIZE" -gt $((16 * 1024 * 1024)) ]; then
    echo "error: implausible kernel size: ${KERNEL_SIZE}" >&2
    exit 1
fi
# The flat binary must cover .bss as well: the loader copies file bytes over
# memory that firmware is not required to have zeroed.
CURRENT_SIZE="$(wc -c < "$BUILD/KERNEL.BIN")"
if [ "$CURRENT_SIZE" -lt "$KERNEL_SIZE" ]; then
    "$TRUNCATE" -s "$KERNEL_SIZE" "$BUILD/KERNEL.BIN"
fi

# Sanity-check the PE image: EFI application subsystem and base relocations.
# Capture the tool output first: `objdump ... | grep -q` makes objdump die on
# SIGPIPE as soon as grep matches, and `set -o pipefail` turns that into a
# spurious failure of the whole check.
if command -v objdump >/dev/null 2>&1; then
    PE_HEADERS="$(objdump -p "$BUILD/BOOTX64.EFI")"
    if ! grep -q "EFI application" <<<"$PE_HEADERS"; then
        echo "error: BOOTX64.EFI is not an EFI application" >&2
        exit 1
    fi
    PE_SECTIONS="$(objdump -h "$BUILD/BOOTX64.EFI")"
    if ! grep -q "\.reloc" <<<"$PE_SECTIONS"; then
        echo "error: BOOTX64.EFI has no base relocations" >&2
        exit 1
    fi
fi

printf '\nbuilt:\n'
printf '  %-48s %8s bytes\n' "$BUILD/BOOTX64.EFI" "$(wc -c < "$BUILD/BOOTX64.EFI")"
printf '  %-48s %8s bytes (link 0x100000-0x%x)\n' \
    "$BUILD/KERNEL.BIN" "$(wc -c < "$BUILD/KERNEL.BIN")" "$KERNEL_SIZE"
