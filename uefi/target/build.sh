#!/usr/bin/env bash
# Run from the repository; delegates to the maintained build helper.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
export LINUX_INC="${LINUX_INC:-/mnt/c/Users/hemin/linux-6.17-inc}"
exec bash "$ROOT/uefi/tools/build_stack.sh"
