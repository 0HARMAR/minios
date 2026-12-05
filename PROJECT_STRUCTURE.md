# Project structure

```
mini-os/
├── uefi/                  UEFI loader, mini-OS kernel, wireless port
│   ├── kernel/            mini-OS kernel and platform glue
│   ├── migrate-src/       current in-tree wireless port source
│   ├── linux-port/        selected whole-file Linux ports
│   ├── target/            target-machine build/test bundle
│   └── tools/             build helpers
├── linux-wireless/        instrumented Linux wireless source subset
│   ├── drivers/net/wireless/intel/iwlwifi/
│   ├── net/mac80211/
│   ├── net/wireless/
│   ├── include/
│   └── arch/x86/
├── linux-reference/       local reference image artifacts (gitignored)
├── long-mode/             original BIOS boot code
└── protected-mode/        original protected-mode boot code
```

## Current direction

Branch `cut-linux-wireless` progressively reduces the working Linux wireless
tree in `linux-wireless/` to the smallest subset needed to reproduce:

```
scan -> auth -> assoc -> connected
```

`linux-wireless/` is the exact instrumented source from the Linux image that
successfully completed the connection.  `linux-reference/` holds its image,
kernel, initramfs, config, and logs but is intentionally not committed.
