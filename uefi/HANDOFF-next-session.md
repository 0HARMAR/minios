> **2026-12-04 更新**：当前源码架构、已验证结果、`rd=0` 卡点和实验记录以
> [`WIFI_STATUS.md`](WIFI_STATUS.md) 为准；目标机构建/测试脚本集中在
> [`target/`](target/)。本文件下面关于 `vendor/` 路径、旧 IP 和旧页池的描述已过时。

# 交接：mini-OS 里让 iwlwifi 完成 scan → auth → assoc（分支 `wifi-bringup`）

> 这是一份可直接粘贴给新会话的交接提示词。目标：继续把 **assoc（关联）** 做完。

## 0. 任务与铁律

- 仓库 `/home/harmar/mini-os`，分支 `wifi-bringup`。UEFI mini-OS 里跑 vendored Linux iwlwifi/mac80211/cfg80211，目标是真实扫到 WiFi 并连上开放 AP `realme`。
- **必须对照 Linux 源码**（本仓库 `uefi/vendor/` 就是 v6.17 的拷贝；可疑处直接和 upstream 逐行 diff）。
- **判断"空桩"前必须全仓库 grep 强符号**：`stack_stubs.c` 里的 `weak` 只是占位符，适配层（`kernel/drivers/wifi/stack_platform*.c`）里有强定义会覆盖它。
- 测试机在 Windows+WSL，IP 常变（上次 `10.106.32.213`），用户 `hemin` / `Hemingyang!ms`。
- **不要**在没有用户指示时手动重启测试机；异常/卡死已能自动恢复（见 §5）。

## 1. 一轮完整流程（每轮 ~65–95 s，全自动）

```bash
# 本地：把改过的文件 scp 到 C:\Users\hemin\mini-os\uefi\...
# 远端编译（示例脚本 /mnt/c/Users/hemin/rbNN.sh）：
cd /mnt/c/Users/hemin/mini-os/uefi
bash tools/cc_stack_obj.sh <src.c> <build/stack/xxx.o> iwlwifi   # 单文件编译
export STACK=1; bash build.sh
MINIOS_SKIP_BUILD=1 bash mkdisk.sh
sha256sum build/minios-uefi.img

# 写盘、设启动项、重启进 mini-OS
powershell -File C:\Users\hemin\mini-os\uefi\tools\write-usb.ps1 -DiskNumber 1 -Image ...\build\minios-uefi.img
bcdedit /set {fwbootmgr} bootsequence {c0467918-59e1-11f0-b177-c0a7ee72f1ac}
shutdown /r /t 2 /f
# mini-OS 跑完自己 PCH 复位回 Windows；每 8 s 轮询 hostname 直到回来
# 读日志
powershell -File C:\Users\hemin\readlog.ps1    # 写到 Desktop\MiniOSLog-current.bin
# scp 回来，去掉 "UEFI log: status=..." 行后看
```

SSH 免交互：`SSH_ASKPASS=/tmp/askpass.sh SSH_ASKPASS_REQUIRE=force setsid -w ssh -o PreferredAuthentications=password -o PubkeyAuthentication=no ...`。

## 2. 当前进度

**已成功**
- 全信道扫描，每轮 16–23 个 BSS，SSID/IE 解析正确（`BSSADD: ... ssid='realme'`）。
- `cfg80211_connect` 返回 0；mac80211 建好 AUTH 帧；站点插入成功（`PREP: after sta_info_insert err=0`）；驱动 `sta_state` 回调正常。
- AUTH 帧**确实进入传输层 TX 环**：`TXQ_GEN2: q=1 len=30 fc=0x00b0`，TFD 三个 TB 长度/地址都正确。
- 历史上**认证成功过一次**（`6: authenticated`，AP 有回应），说明链路是通的。

**当前卡点**
- 固件**从不消费**动态 TX 队列：门铃写了（`wr` 1→2→3），`rd` 永远是 0，没有任何 `TX_CMD(0x1c)` 响应，AP 不回 AUTH。
- 读 SCD 寄存器（PRPH）返回 `0xa5a5a5a2` = `WMAL_TIMEOUT_VAL`（`iwl-prph.h:520`）= **PRPH 读超时**，怀疑 MAC 访问/时钟门控没打开（未证实）。
- 最近两次运行在**扫描阶段**就 `#GP`（`rip≈0x1d3a57`，在 `wifi_scan_realme` 里），没跑到 TX，所以 MAC access 假设**还没验证**。

## 3. 已修好的真 bug（按重要性）

| 位置 | Bug / 修法 |
|---|---|
| `kernel/drivers/wifi/stack_rhashtable.c:48` | `rhashtable_init_noprof` 没装默认 `hashfn` → mac80211 插 AP 站点时调 NULL → 长期存在的 `#GP rip=0x2`。修：`if (!ht->p.hashfn) ht->p.hashfn = jhash;` |
| `kernel/drivers/wifi/stack_skb.c:161,187,243` | `skb_add_rx_frag_netmem` 真实现（含 page refcount）、`pskb_expand_head` 复制 `skb_shared_info`、frag 版 `skb_copy_bits`/`__pskb_pull_tail`/`sk_skb_reason_drop`。修好"扫不到 SSID/IE 全 0" |
| `kernel/drivers/wifi/stack_platform_linux.c:476+` | NAPI 重入保护（`minios_napi_active/pending`）→ 修 RX 环记账错乱导致的固件 SW_ERR；页池 `__free_pages` 改成 Linux 语义（减引用、归零才回收） |
| `vendor/iwlwifi/mvm/utils.c:430` | `STATISTICS_CMD` 改 `CMD_ASYNC`：同步发送时固件不回 → `STATUS_SYNC_HCMD_ACTIVE` 永久置位 → 之后所有命令 "a command is already active" |
| `vendor/iwlwifi/mvm/nvm.c:405-434` | MCC 改 `WIDE_ID(LONG_GROUP, MCC_UPDATE_CMD)`；且 `minios_scan_done` 后跳过 post-scan MCC（否则固件扫描后必死） |
| `vendor/iwlwifi/mvm/mac80211.c:4330` | 只给 AUTH（`info->subtype==0x00b0`）做 session protection；关联阶段第二个 `SESSION_PROTECTION_CMD` 固件不应答 → 超时 → 强制 NMI |
| `kernel/arch/idt.c` | 异常处理：刷日志 + PCH 0xCF9 复位（自动回 Windows），已实测 |
| `kernel/arch/watchdog.c`（新）+ `kernel/kernel.c` | LAPIC 定时器看门狗：20 s 无心跳、150 s 测试上限 → 复位 |
| `kernel/lib/uefi_log.c:106` | 日志上限 30 KB → 60 KB |
| 构建 | mac80211/cfg80211 全部 57 个对象 + 38 个 iwlwifi 对象从本树重编（ABI 一致）；`pcie/drv.o` 必须用预编译原件（本树 `pcie/drv.c` 缺 `34f0/0234` 设备项） |

## 4. 下一步（按顺序）

1. **修掉扫描阶段的新崩溃**：拿当前 `build/KERNEL.ELF` 把 `0x1d3a57` 符号化；嫌疑是最后一次 `tx-gen2.c` 改动（MAC access 握手）。先 revert 它确认是否回归。
2. **验证 MAC access**：在能跑到 TX 的轮次里打印 `CSR_GP_CNTRL`（前/后）和 SCD 读回值，看是否从 `0xa5a5a5a2` 变正常。
3. 若 PRPH 依旧超时：查 `iwl_pcie_apm_init`/`iwl_pcie_set_pwr` 是否真跑了、设备是否掉进低功耗；**对照适配层**（`stack_platform_linux.c`、`stack_stubs.c`）与 Linux PCI/PM 行为——真正的缺失步大概率在这一层。
4. TX 通了之后：看 ASSOC 交换；并修 `corrupt beacon`（现在 `mvm/rxmq.c` 的 IEWALK 从偏移 24 开始，beacon 的 IE 实际从 **36** 开始——先修这个偏移再看 IE 是否真坏）。

## 5. 已就位的自动恢复 / 注意事项

- 异常 → 刷日志 + 复位；卡死 → 20 s 看门狗；测试总超时 150 s。**无需手动重启**。
- `klog` 不支持 `%.*s`、`%pM`，用十六进制字节打印。
- `klog_flush_each = 0`（逐行写 UEFI 变量会让一轮变 400 s）。
- 对象名规则：`build/stack/mac_*.o`、`wif_*.o`、`mvm_*.o`、`iwl__home_harmar_wifi-a1_iwlwifi_<路径/→_>.c.o`。**不要**把 `trans.c` 编译进 `trans-gen2` 的对象（会重复定义）；原件在本仓 `uefi/build/stack/` 可恢复。
- 设备：Intel 9560 CNVi `8086:34f0` sub `0234`，MAC `04:33:c2:0a:39:99`，FW `iwlwifi-Qu-c0-jf-b0-77.ucode`（build `6eaf654b`）。目标 AP：开放网络 `realme`（BSSID `26:f3:78:32:5d:34`，按 SSID 查）。
- 认证本身有点碰运气：历史上有一次 try 2 成功。

## 6. 提交建议

改动的 50 个文件里，**真修复**集中在：
`kernel/arch/{idt,apic}.c`、`kernel/arch/watchdog.c`(新)、`kernel/kernel.c`、`kernel/lib/uefi_log.c`、
`kernel/drivers/wifi/{stack_skb,stack_platform_linux,stack_platform,stack_rhashtable,stack_scan,stack_probe,stack_wq,stack_stubs}.c`、
`vendor/iwlwifi/{iwl-trans,mvm/{mac80211,mld-mac80211,nvm,ops,rx,rxmq,scan,sta,tx,utils}}.c`、
`vendor/iwlwifi/pcie/gen1_2/{rx,trans,tx-gen2,tx}.c`、
`vendor/linux/net/{mac80211/{driver-ops,main,mlme,rate,rx,scan,sta_info,tx},wireless/{rdev-ops,scan}}.c`、
`vendor/linux/net/mac80211/*`、`uefi/build.sh`、`uefi/kernel/kernel.lds`。

其中**大量是临时 klog 探针**（`TXQ_GEN2`、`RXPKT`、`RXMQ`、`RXHANDOFF`、`BSSADD`、`IEINFO`、`PULLTAIL`、`MVM_TX`、`MACTX`、`RC_*`、`PREP:`、`SIF:`、`DCM:`、`SCD_*`、`TXCMD`、`CREATESKB`、`IEWALK`、`WAKE_TXQ`、`TXQ_*`、`DRV_STA_STATE`、`HCMD/CMD`、`STA_STATE` 等）。建议提交分两笔：
1. `wifi: fix RX/skb/rhashtable/NAPI/page-pool and FW command handling (scan works)`
2. `wifi: add watchdog, auto-reset on exception, larger persistent log`

探针先保留（还在调试），等 assoc 通了再统一清理。
