# 栈桩审计（stack_stubs.c -> 镜像）

## 方法与数字

- `uefi/kernel/drivers/wifi/stack_stubs.c` 自动生成：428 个 `__attribute__((weak)) long f(void) { return 0; }` 桩。
- 链接后仍未被真实现覆盖（`nm KERNEL.ELF` 里仍是 `W`）：**308** 个。
- 本版起每个桩第一次被调用会打印 `STUB: <name>`，被省略的步骤会直接出现在启动日志里。

## P0 — 会静默改变行为，必须补真实现

### P0-1 数据符号被伪装成函数（最危险：读到的是桩的机器码）
  init_net  init_uts_ns  kmalloc_caches  net_ns_type_operations  phys_base  shipped_regdb_certs
  shipped_regdb_certs_len  this_cpu_off

### P0-2 清零分配恒失败
  vzalloc_noprof
（本版已补 `vzalloc_noprof`）

### P0-3 时间 / 定时
  ktime_get  ktime_get_coarse_with_offset  ktime_get_seconds  ktime_get_with_offset  ns_to_timespec64  round_jiffies
  round_jiffies_relative  round_jiffies_up

### P0-4 ACPI/UEFI/DMI 平台表（SAR、TX 功率、PPAG、SGOM、UATS、TAS）
  acpi_check_dsm  acpi_evaluate_dsm  acpi_evaluate_object  acpi_get_handle  dmi_check_system  dmi_get_system_info
  is_acpi_device_node  iwl_uefi_get_dsbr  iwl_uefi_get_dsm  iwl_uefi_get_eckv  iwl_uefi_get_ewrd_table  iwl_uefi_get_mcc
  iwl_uefi_get_phy_filters  iwl_uefi_get_pnvm  iwl_uefi_get_ppag_table  iwl_uefi_get_pwr_limit  iwl_uefi_get_reduced_power  iwl_uefi_get_sgom_table
  iwl_uefi_get_step_table  iwl_uefi_get_tas_table  iwl_uefi_get_uats_table  iwl_uefi_get_wbem  iwl_uefi_get_wgds_table  iwl_uefi_get_wrds_table
  iwl_uefi_handle_tlv_mem_desc  iwl_uefi_reduce_power_parse

### P0-5 crypto / 校验
  __crypto_memneq  __crypto_xor  arc4_crypt  arc4_setkey  crc32_be  crc32_le
  crypto_aead_decrypt  crypto_aead_encrypt  crypto_aead_setauthsize  crypto_aead_setkey  crypto_alloc_aead  crypto_alloc_shash
  crypto_alloc_skcipher  crypto_destroy_tfm  crypto_shash_digest  crypto_shash_finup  crypto_shash_init  crypto_shash_setkey
  crypto_skcipher_decrypt  crypto_skcipher_encrypt  crypto_skcipher_setkey  csum_partial  sg_init_one  sg_init_table
  sg_nents  sg_pcopy_from_buffer

### P0-6 其它会静默破坏语义的
  ___pskb_trim  __init_swait_queue_head  __pskb_pull_tail  __tasklet_schedule  delayed_work_timer_fn  dev_addr_mod
  eth_mac_addr  eth_type_trans  ether_setup  finish_wait  gcd  idr_alloc
  idr_destroy  idr_find  idr_for_each  idr_get_next  idr_remove  init_wait_entry
  netdev_rss_key_fill  prepare_to_wait_event  pskb_expand_head  sized_strscpy  skb_trim  sort
  sscanf  strnlen  tasklet_kill  tasklet_setup  tasklet_unlock_wait  timer_delete
  timer_delete_sync  timer_init_key  timer_shutdown_sync

## P1 — 需逐个判断（不少在 TX/RX 路径上）
  ___ratelimit  __dev_queue_xmit  __dma_sync_single_for_cpu  __dma_sync_single_for_device  __nla_parse  __request_module
  __skb_get_hash_net  __skb_gso_segment  _dev_crit  cfg80211_check_station_change  cfg80211_gtk_rekey_notify  cfg80211_tdls_oper_request
  class_register  class_unregister  debugfs_change_name  debugfs_create_dir  debugfs_remove  dev_alloc_name
  dev_change_net_namespace  dev_close  dev_driver_string  dev_kfree_skb_any_reason  dev_set_name  device_add
  device_del  device_initialize  device_release_driver  device_rename  device_reprobe  device_set_wakeup_enable
  do_trace_netlink_extack  drop_reasons_register_subsys  drop_reasons_unregister_subsys  dump_stack  faux_device_destroy  firmware_request_nowarn
  for_each_thermal_trip  gro_receive_skb  key_put  keyring_alloc  kfree_skb_list_reason  kobject_uevent_env
  led_trigger_blink  led_trigger_blink_oneshot  led_trigger_event  led_trigger_register  led_trigger_unregister  maybe_trace_iwlwifi_dev_rx
  module_put  net_ratelimit  netdev_err  netdev_info  netdev_set_default_ethtool_ops  netlink_unicast
  nl80211hdr_put  nla_find  nla_put  nla_put_64bit  pm_wakeup_dev_event  print_hex_dump
  ptp_clock_index  ptp_clock_register  ptp_clock_unregister  rcu_barrier  register_inet6addr_notifier  register_inetaddr_notifier
  rfkill_blocked  rfkill_resume_polling  rfkill_set_hw_state_reason  rfkill_soft_blocked  sk_skb_reason_drop  synchronize_irq
  synchronize_net  sysfs_create_link  sysfs_remove_link  thermal_cooling_device_register  thermal_cooling_device_unregister  thermal_zone_device_enable
  thermal_zone_device_priv  thermal_zone_device_register_with_trips  thermal_zone_device_unregister  thermal_zone_device_update  try_module_get  tso_build_data
  tso_build_hdr  tso_start  unregister_inet6addr_notifier  unregister_inetaddr_notifier  unregister_netdevice_queue  verify_pkcs7_signature
  x509_load_certificate_list

## P2 — 合法 no-op（保留桩，仍会打印一次）
  __hw_addr_init  __hw_addr_sync  __hw_addr_unsync  __irq_apply_affinity_hint  __local_bh_enable_ip  __netif_napi_del_locked
  __num_online_cpus  __rht_bucket_nested  _iwl_dbg_tlv_time_point  cfg80211_assoc_comeback  cfg80211_bss_color_notify  cfg80211_ch_switch_notify
  cfg80211_ch_switch_started_notify  cfg80211_control_port_tx_status  cfg80211_cqm_beacon_loss_notify  cfg80211_cqm_pktloss_notify  cfg80211_cqm_rssi_notify  cfg80211_cqm_rssi_notify_work
  cfg80211_del_sta_sinfo  cfg80211_epcs_changed  cfg80211_free_coalesce  cfg80211_leave_mesh  cfg80211_links_removed  cfg80211_mgmt_tx_status_ext
  cfg80211_nan_func_terminated  cfg80211_nan_match  cfg80211_new_sta  cfg80211_probe_status  cfg80211_ready_on_channel  cfg80211_remain_on_channel_expired
  cfg80211_report_obss_beacon_khz  cfg80211_report_wowlan_wakeup  cfg80211_rx_control_port  cfg80211_rx_spurious_frame  cfg80211_rx_unexpected_4addr_frame  cfg80211_rx_unprot_mlme_mgmt
  cfg80211_schedule_channels_check  cfg80211_sta_opmode_change_notify  cfg80211_tx_mgmt_expired  const_current_task  ethtool_op_get_link  flush_delayed_work
  get_device  get_random_bytes  get_random_u16  get_random_u8  hugetlb_optimize_vmemmap_key  ip_send_check
  ipv6_ext_hdr  iwl_dbg_tlv_alloc  iwl_dbg_tlv_del_timers  iwl_dbg_tlv_free  iwl_dbg_tlv_init  iwl_dbg_tlv_init_cfg
  iwl_dbg_tlv_load_bin  iwl_mvm_ftm_abort  iwl_mvm_ftm_initiator_smooth_config  iwl_mvm_ftm_initiator_smooth_stop  iwl_mvm_ftm_lc_notif  iwl_mvm_ftm_range_resp
  iwl_mvm_ftm_responder_clear  iwl_mvm_ftm_responder_stats  iwl_mvm_ftm_restart  iwl_mvm_ftm_restart_responder  iwl_mvm_ftm_start  iwl_mvm_ftm_start_responder
  kasprintf  kernel_param_lock  kernel_param_unlock  kvfree_call_rcu  nl80211_build_scan_msg  nl80211_common_reg_change_event
  nl80211_exit  nl80211_init  nl80211_michael_mic_failure  nl80211_mlo_reconf_add_done  nl80211_notify_iface  nl80211_notify_wiphy
  nl80211_parse_chandef  nl80211_parse_random_mac  nl80211_put_sta_rate  nl80211_radar_notify  nl80211_send_ap_stopped  nl80211_send_assoc_timeout
  nl80211_send_auth_timeout  nl80211_send_beacon_hint_event  nl80211_send_connect_result  nl80211_send_deauth  nl80211_send_disassoc  nl80211_send_disconnected
  nl80211_send_ibss_bssid  nl80211_send_mgmt  nl80211_send_port_authorized  nl80211_send_roamed  nl80211_send_rx_assoc  nl80211_send_rx_auth
  nl80211_send_scan_msg  nl80211_send_scan_start  nl80211_send_sched_scan  put_device  rb_erase  rb_insert_color
  refcount_warn_saturate  register_pernet_device  rhashtable_free_and_destroy  rhashtable_insert_slow  rhltable_init_noprof  rht_bucket_nested
  rht_bucket_nested_insert  rtnl_lock  rtnl_unlock  schedule  sock_release  system_freezable_wq
  unregister_pernet_device
