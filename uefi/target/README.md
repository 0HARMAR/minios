# Target build/test bundle

All target-machine build, flash, boot and log scripts in one place.
The repository itself remains the source of truth; this directory is the
bundle to keep when cleaning disks.

## Contents

| Path | Purpose |
|---|---|
| `build.sh` | Build wrapper; calls `uefi/tools/build_stack.sh` |
| `run-usb.ps1` | Flash `uefi/build/minios-uefi.img` to disk 1 |
| `readlog.ps1` | Dump the MiniOS UEFI log to Desktop |
| `scripts/build.sh`, `scripts/mkdisk.sh`, `scripts/cc_stack_obj.sh` | Archival copies of the build scripts (not standalone; use `build.sh`) |
| `scripts/write-usb.ps1` | USB writer (explicit `-Image` path is supplied by `run-usb.ps1`) |
| `scripts/boot.ps1` | Set the one-shot UEFI boot entry and reboot |
| `scripts/read-minios-log.ps1` | Actual UEFI-variable log reader |
| `scripts/precheck.ps1`, `scripts/read-minios-log.ps1` | Target helpers |
| `firmware/iwlwifi-Qu-c0-jf-b0-77.ucode` | API 77 firmware, build `6eaf654b` (sha256 `5bfa97c5...`) |
| `docs/STATUS.md` | Current port status and blocker |

## Build (on the target, WSL)

From the repository root:

```bash
LINUX_INC=/mnt/c/Users/hemin/linux-6.17-inc bash uefi/target/build.sh
```

`LINUX_INC` must point at the full Linux v6.17 header tree. The build helper
sets `STACK=1`, runs `uefi/build.sh`, then `mkdisk.sh` with
`MINIOS_SKIP_BUILD=1`, and prints the image SHA256.

## Flash / boot / read log (Windows PowerShell)

Repository path on the target: `C:\Users\hemin\mini-os`.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File C:\Users\hemin\mini-os\uefi\target\run-usb.ps1 -DiskNumber 1
powershell -NoProfile -ExecutionPolicy Bypass -File C:\Users\hemin\mini-os\uefi\target\scripts\boot.ps1
# after the board comes back:
powershell -NoProfile -ExecutionPolicy Bypass -File C:\Users\hemin\mini-os\uefi\target\readlog.ps1
```

`readlog.ps1` writes `%USERPROFILE%\Desktop\MiniOSLog-current.bin`.

## Target host

Last known address: `10.11.146.213`, user `hemin`. The address changes; do not
hardcode it in repository files. Credentials are not stored here.

## Firmware

The 9560 needs API 77 only:
`iwlwifi-Qu-c0-jf-b0-77.ucode`. The bundled build `6eaf654b` is the current
one; other API-77 builds tested (`f92b5fed`, `2dda880d`) did not change the
`rd=0` blocker.

## Do not use /tmp

Build/test scripts and source drops belong in the repository, not `/tmp`
(that filesystem is wiped on reboot). Use this directory or `uefi/tools/`.
