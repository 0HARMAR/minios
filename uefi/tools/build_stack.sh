#!/usr/bin/env bash
#
# Build the ported iwlwifi stack image from the repository (not /tmp).
# The Linux header tree is machine-specific, so pass it explicitly:
#
#   LINUX_INC=/mnt/c/Users/hemin/linux-6.17-inc ./uefi/tools/build_stack.sh
#
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UEFI="$(cd "$HERE/.." && pwd)"

: "${LINUX_INC:?set LINUX_INC to the full Linux v6.17 header tree}"

export STACK=1
export LINUX_INC

bash "$UEFI/build.sh"
MINIOS_SKIP_BUILD=1 bash "$UEFI/mkdisk.sh"
sha256sum "$UEFI/build/minios-uefi.img"
