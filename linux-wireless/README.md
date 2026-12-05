# Instrumented Linux wireless source

This is the wireless source subset from the Linux 6.17.3 tree that built the
working reference image:

```
/home/harmar/mini-os/linux-reference/linux-capture.img
sha256 a9ecb04d7c8511bdd17efc69b8af3cd305ac980681577a4302c80b966c423559
```

It contains:

```
drivers/net/wireless/intel/iwlwifi/
net/mac80211/
net/wireless/
include/
arch/x86/
lib/
```

1361 files, about 22 MiB. The files contain the temporary `MINIOS_` probes
that produced the captured scan/auth/assoc path and state dumps.

The connection-path call chain is documented in `CONNECT-PATH.md`.

The clean upstream wireless subset is no longer kept separately; use this tree
and ignore/remove the `MINIOS_` probes when reading.
