# Linux connect-path source (the image that worked)

Extracted from the Linux 6.17.3 tree that built the working reference image:

```
linux-capture.img
sha256 a9ecb04d7c8511bdd17efc69b8af3cd305ac980681577a4302c80b966c423559
```

This is not the whole kernel. It is the 32 source/header files that implement
the successful scan -> auth -> assoc -> connected path in that image.

## Call chain

```
iw connect realme
  -> nl80211_connect                         net/wireless/nl80211.c
     -> cfg80211_connect                     net/wireless/sme.c
        -> cfg80211_sme_connect              net/wireless/sme.c
           -> cfg80211_get_bss               net/wireless/scan.c
           -> cfg80211_conn_do_work          net/wireless/sme.c
              -> rdev_auth
                 -> ieee80211_auth           net/mac80211/mlme.c
                    -> ieee80211_send_auth   net/mac80211/util.c
                       -> iwl_mvm_sta_alloc_queue
                          -> iwl_txq_dyn_alloc
                             -> SCD_QUEUE_CONFIG_CMD
                       -> iwl_txq_gen2_tx    iwlwifi/pcie/gen1_2/tx-gen2.c
              -> rdev_assoc
                 -> ieee80211_assoc
                    -> iwl_mvm_mld_add_sta
                       -> STA_CONFIG_CMD
```

## Key files

```
net/wireless/nl80211.c        nl80211_connect
net/wireless/sme.c            cfg80211_connect / sme_connect / conn_do_work
net/wireless/scan.c           cfg80211_get_bss / scan result
net/wireless/core.c           wiphy/rdev plumbing

net/mac80211/mlme.c           ieee80211_auth / assoc
net/mac80211/util.c           ieee80211_send_auth
net/mac80211/tx.c             TX enqueue path
net/mac80211/rx.c             RX auth/assoc handling
net/mac80211/driver-ops.h     drv_mgd_prepare_tx / drv_auth
net/mac80211/ieee80211_i.h    internal state

iwlwifi/iwl-trans.c           iwl_trans_send_cmd
iwlwifi/iwl-trans.h           transport/queue structures
iwlwifi/pcie/gen1_2/tx-gen2.c iwl_txq_gen2_tx / TFD
iwlwifi/pcie/gen1_2/rx.c      iwl_pcie_irq_msix_handler / iwl_pcie_rx_handle
iwlwifi/pcie/gen1_2/trans.c   iwl_pcie_init_msix_handler
iwlwifi/pcie/gen1_2/internal.h

iwlwifi/mvm/mac80211.c         iwl_mvm_mac_mgd_prepare_tx / iwl_mvm_protect_assoc
iwlwifi/mvm/sta.c             iwl_mvm_sta_alloc_queue
iwlwifi/mvm/mld-sta.c         iwl_mvm_mld_cfg_sta / STA_CONFIG_CMD
iwlwifi/mvm/tx.c              iwl_mvm_tx_mpdu
iwlwifi/mvm/rx.c              iwl_mvm_rx_tx_cmd
iwlwifi/mvm/time-event.c      session protection
iwlwifi/mvm/ops.c             MLD capability / mld_api_is_used
iwlwifi/mvm/scan.c            scan command/notification

iwlwifi/fw/api/commands.h     command IDs
iwlwifi/fw/api/mac-cfg.h      LINK_CONFIG_CMD / STA_CONFIG_CMD
iwlwifi/fw/api/datapath.h     SCD_QUEUE_CONFIG_CMD
iwlwifi/fw/api/tx.h           TX command layout
```

## Notes

These files are exactly from the working Linux tree. Some contain the temporary
`MINIOS_` trace probes that produced the logged connect path.

The clean upstream wireless subset (without probes) is kept separately at:

```
/home/harmar/mini-os/linux-wireless-src/
```

The full image/boot artifacts are at:

```
/home/harmar/mini-os/linux-reference/
```
