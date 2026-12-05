#!/usr/bin/env bash
#
# cc_stack_obj.sh - compile one vendored Linux-wireless source into build/stack.
#
#   ./tools/cc_stack_obj.sh <source.c> <output.o> <KBUILD_MODNAME> [extra cflags...]
#
# The stack build is otherwise driven by build.sh (STACK=1), which only links
# the prebuilt objects in build/stack.  This script pins the include set and
# the UEFI-friendly flags used for every vendored object:
#
#   -nostdinc + the vendored linux-headers tree
#   -ffreestanding, no PIC/PIE, no red zone, no SSE/MMX/x87, small code model
#   - the trace_off.h prelude (tracepoints are not a hardware contract)
#
# Extra flags (for example -DCONFIG_IWLMVM=1 for pcie/drv.c) are appended.
set -euo pipefail

if [ $# -lt 3 ]; then
    sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//'
    exit 1
fi

SRC=$1
OUT=$2
MOD=$3
shift 3
EXTRA=("$@")
POST_INCLUDE="${POST_INCLUDE:-}"
POST_INCLUDE_ARG=()
if [ -n "$POST_INCLUDE" ]; then
    POST_INCLUDE_ARG=(-include "$POST_INCLUDE")
fi

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
H="${STACK_SRC_ROOT:-$HERE/migrate-src}"
if [ -d "$H/iwlwifi" ]; then
    IWL="$H/iwlwifi"
    ARCH="$H/arch-x86"
else
    IWL="$H/drivers/net/wireless/intel/iwlwifi"
    ARCH="$H/arch/x86"
fi
GCCINC="$(gcc -print-file-name=include)"

gcc -O2 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie \
    -mno-red-zone -mno-sse -mno-mmx -mno-80387 -mcmodel=small -std=gnu11 \
    -nostdinc -isystem "$GCCINC" \
    -I "$ARCH/include" -I "$ARCH/include/generated" \
    -I "$H/include" -I "$ARCH/include/uapi" \
    -I "$ARCH/include/generated/uapi" -I "$H/include/uapi" \
    -I "$H/include/generated/uapi" -I "$H/include/generated" \
    -I "$IWL" -I "$IWL/mvm" -I "$IWL/fw/api" -I "$IWL/pcie" -I "$IWL/cfg" \
    -D__KERNEL__ \
    -DKBUILD_MODNAME="\"$MOD\"" -DKBUILD_MODFILE="\"$MOD\"" \
    -DKBUILD_BASENAME='"x"' \
    "${EXTRA[@]}" \
    -include "$H/include/linux/compiler-version.h" \
    -include "$H/include/linux/kconfig.h" \
    -include "$H/include/linux/compiler_types.h" \
    -include "$HERE/kernel/drivers/wifi/trace_off.h" \
    "${POST_INCLUDE_ARG[@]}" \
    -c "$SRC" -o "$OUT"
