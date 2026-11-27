#!/usr/bin/env bash
# Phase-1 vendor compile spike.  No output objects: syntax only.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
INC="-I $HERE/lkpi -I $HERE/iwlwifi -I $HERE/iwlwifi/fw/api -I $HERE/iwlwifi/pcie -I $HERE/iwlwifi/pcie/gen1_2"
FILES="
iwlwifi/pcie/gen1_2/trans.c
iwlwifi/pcie/gen1_2/trans-gen2.c
iwlwifi/pcie/gen1_2/rx.c
iwlwifi/pcie/gen1_2/tx.c
iwlwifi/pcie/gen1_2/tx-gen2.c
iwlwifi/pcie/ctxt-info.c
iwlwifi/pcie/ctxt-info-v2.c
iwlwifi/fw/img.c
iwlwifi/fw/init.c
iwlwifi/fw/paging.c
iwlwifi/fw/smem.c
iwlwifi/fw/notif-wait.c
iwlwifi/fw/dump.c
"
total=0
for f in $FILES; do
    out=$(cd "$HERE" && gcc -fsyntax-only -std=gnu11 -D__KERNEL__ $INC "$f" 2>&1)
    n=$(echo "$out" | grep -c 'error:')
    printf "%-40s errors=%s\n" "$f" "$n"
    total=$((total+n))
done
printf "TOTAL errors=%s\n" "$total"
exit $([ "$total" -eq 0 ] && echo 0 || echo 1)
