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
# The legacy STACK=0 hand-written driver was removed; only the ported stack is built.
STACK=1
# Full Linux v6.17 source tree used as the header fallback for the ported
# net/core files.  migrate-src/ stays the primary (configured) include tree.
LINUX_INC="${LINUX_INC:-}"
# Phase-1 control variables: keep the Linux skb port and/or the gen2 doorbell
# MAC-access interposer switchable so each test changes one variable.
USE_LINUX_SKB="${USE_LINUX_SKB:-1}"
NO_DOORBELL_MAC_ACCESS="${NO_DOORBELL_MAC_ACCESS:-0}"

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
    -I"$HERE/kernel/drivers/wifi"
)

CFLAGS+=(-DIWL_STACK)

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
    GLUE_SRCS=(stack_fw stack_platform stack_platform_linux stack_probe
               stack_rhashtable stack_scan stack_nl80211_scan stack_stubs
               stack_wq stack_linux_port)
    GLUE_EXTRA=()
    if [ "$NO_DOORBELL_MAC_ACCESS" = "1" ]; then
        GLUE_EXTRA+=(-DWIFI_DISABLE_DOORBELL_MAC_ACCESS)
    fi
    # The old hand-written DMA/skb objects must not survive in build/stack.
    rm -f "$BUILD/stack/stack_dma.o"
    if [ "$USE_LINUX_SKB" = "1" ]; then
        # Linux net/core/skbuff.c replaces the hand-written stack_skb.c; drop
        # the stale object so the wildcard link cannot define its symbols too.
        rm -f "$BUILD/stack/stack_skb.o"
    else
        rm -f "$BUILD/stack/linux_skbuff.o"
        GLUE_SRCS+=(stack_skb)
    fi
    for src in "${GLUE_SRCS[@]}"; do
        bash "$HERE/tools/cc_stack_obj.sh" \
            "$HERE/kernel/drivers/wifi/$src.c" "$BUILD/stack/$src.o" wifi \
            -I"$HERE/kernel/drivers/wifi" \
            -I"$HERE/migrate-src/net/wireless" \
            -I"$HERE/migrate-src/net/mac80211" \
            "${GLUE_EXTRA[@]}"
    done

    # Phase 1 port: use Linux's own net/core/skbuff.c instead of the hand
    # written stack_skb.c.  The source file is kept verbatim; only the header
    # fallback differs.  Unused functions stay in the object and their kernel
    # dependencies are satisfied by the weak stubs (or ported later).
    # Whole-file kernel/dma port: mapping.c + direct.c, unmodified.  The
    # post-include selects the upstream-valid no-SWIOTLB/no-IOMMU config.
    DMA_PORT_CFLAGS=(
        -I"$HERE/linux-port/include"
        -I"$LINUX_INC/include"
        -I"$LINUX_INC/arch/x86/include"
        -I"$LINUX_INC/include/uapi"
        -I"$LINUX_INC/arch/x86/include/uapi"
    )
    for f in mapping direct; do
        POST_INCLUDE="$HERE/linux-port/include/minios_dma_config.h" \
        bash "$HERE/tools/cc_stack_obj.sh" \
            "$HERE/linux-port/kernel/dma/$f.c" \
            "$BUILD/stack/linux_dma_$f.o" dma \
            "${DMA_PORT_CFLAGS[@]}"
    done
    POST_INCLUDE="$HERE/linux-port/include/minios_dma_config.h" \
    bash "$HERE/tools/cc_stack_obj.sh" \
        "$HERE/linux-port/mm/dmapool.c" \
        "$BUILD/stack/linux_dmapool.o" dma \
        "${DMA_PORT_CFLAGS[@]}"
    # Interpose coherent DMA so the dynamic TXQ can use the high window.
    o="$BUILD/stack/linux_dma_mapping.o"
    if [ -f "$o" ] && grep -qE ' T dma_alloc_attrs$' <<<"$(nm "$o")"; then
        "$OBJCOPY" --redefine-sym dma_alloc_attrs=dma_alloc_attrs_real "$o"
    fi
    if [ -f "$o" ] && grep -qE ' T dma_free_attrs$' <<<"$(nm "$o")"; then
        "$OBJCOPY" --redefine-sym dma_free_attrs=dma_free_attrs_real "$o"
    fi

    if [ "$USE_LINUX_SKB" = "1" ]; then
        if [ -z "$LINUX_INC" ]; then
            echo "error: set LINUX_INC to a Linux v6.17 source tree (headers)" >&2
            exit 1
        fi
        LINUX_PORT_INCLUDES=(
            -I"$HERE/linux-port/include"
            -I"$LINUX_INC/include"
            -I"$LINUX_INC/arch/x86/include"
            -I"$LINUX_INC/include/uapi"
            -I"$LINUX_INC/arch/x86/include/uapi"
        )
        bash "$HERE/tools/cc_stack_obj.sh" \
            "$HERE/linux-port/net/core/skbuff.c" \
            "$BUILD/stack/linux_skbuff.o" skbuff \
            "${LINUX_PORT_INCLUDES[@]}"
    fi

    # Symbol-level shims for the upstream objects.  The sources stay byte-for-
    # byte upstream; only the symbol tables change so the glue can provide the
    # entry points and behaviour the UEFI port needs.  Each step is idempotent
    # because build/stack survives across builds.
    prepare_stack_objects() {
        local o sym syms
        for sym in cfg80211_init ieee80211_init iwl_drv_init iwl_mvm_init; do
            for o in "$BUILD"/stack/*.o; do
                syms="$(nm "$o" 2>/dev/null || true)"
                if grep -qE " [tT] ${sym}$" <<<"$syms"; then
                    "$OBJCOPY" --globalize-symbol="$sym" "$o"
                fi
            done
        done
        o="$BUILD/stack/iwl__home_harmar_wifi-a1_iwlwifi_pcie_drv.c.o"
        if [ -f "$o" ] &&
           grep -qE ' T iwl_pci_find_dev_info$' <<<"$(nm "$o")"; then
            "$OBJCOPY" --weaken-symbol=iwl_pci_find_dev_info "$o"
        fi
        o="$BUILD/stack/mvm_nvm.o"
        if [ -f "$o" ] &&
           grep -qE ' T iwl_mvm_update_mcc$' <<<"$(nm "$o")"; then
            "$OBJCOPY" --redefine-sym \
                iwl_mvm_update_mcc=iwl_mvm_update_mcc_real "$o"
        fi
        o="$BUILD/stack/mvm_time-event.o"
        if [ -f "$o" ] &&
           grep -qE ' T iwl_mvm_schedule_session_protection$' <<<"$(nm "$o")"; then
            "$OBJCOPY" --redefine-sym \
                iwl_mvm_schedule_session_protection=iwl_mvm_schedule_session_protection_real \
                "$o"
        fi
        o="$BUILD/stack/mvm_scan.o"
        if [ -f "$o" ] &&
           grep -qE ' T iwl_mvm_rx_umac_scan_complete_notif$' <<<"$(nm "$o")"; then
            "$OBJCOPY" --redefine-sym \
                iwl_mvm_rx_umac_scan_complete_notif=iwl_mvm_rx_umac_scan_complete_notif_real \
                "$o"
        fi
        o="$BUILD/stack/iwl__home_harmar_wifi-a1_iwlwifi_pcie_gen1_2_tx-gen2.c.o"
        if [ -f "$o" ] &&
           grep -qE ' T iwl_txq_gen2_tx$' <<<"$(nm "$o")"; then
            "$OBJCOPY" --redefine-sym \
                iwl_txq_gen2_tx=iwl_txq_gen2_tx_real "$o"
        fi
        o="$BUILD/stack/iwl__home_harmar_wifi-a1_iwlwifi_iwl-io.c.o"
        if [ -f "$o" ] &&
           grep -qE ' T iwl_write32$' <<<"$(nm "$o")"; then
            "$OBJCOPY" --redefine-sym \
                iwl_write32=iwl_write32_real "$o"
        fi
        o="$BUILD/stack/iwl__home_harmar_wifi-a1_iwlwifi_iwl-trans.c.o"
        if [ -f "$o" ] &&
           grep -qE ' T iwl_trans_send_cmd$' <<<"$(nm "$o")"; then
            "$OBJCOPY" --redefine-sym \
                iwl_trans_send_cmd=iwl_trans_send_cmd_real "$o"
        fi
        if [ -f "$o" ] &&
           grep -qE ' T iwl_trans_txq_alloc$' <<<"$(nm "$o")"; then
            "$OBJCOPY" --redefine-sym \
                iwl_trans_txq_alloc=iwl_trans_txq_alloc_real "$o"
        fi
    }
    prepare_stack_objects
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
    "$BUILD/wifi_entry.o" "$BUILD"/stack/*.o \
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
