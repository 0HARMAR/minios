# iwlwifi 移植分析（目标机 Qu C0 / “9560 CNVi”）

> 基准：本仓库 `wifi-bringup` @ `a66fd4c`；上游参考
> `/home/harmar/linux-6.17.3/drivers/net/wireless/intel/iwlwifi`（v6.17.3）。
> 本文回答一个问题：**要移植哪些文件、每份文件取什么、放到哪里、先后顺序。**

## 实现状态（2026-11-22）

A1/A2 已落地并在目标机验证通过：`uefi/kernel/drivers/iwl/`（约 5k 行，
其中约 2.9k 行是原样头文件），已接入 `build.sh` 与 `kernel.c`。实现范围：
PCI/BAR、ownership、persistence、SW reset、22000 power gating、APM、
LTR、TLV 解析、RX/TX 环、context-info/kick、ALIVE，以及 host command、
`INIT_EXTENDED_CFG`/`NVM_ACCESS_COMPLETE`/`INIT_COMPLETE`/`NVM_GET_INFO`。

目标机结果：`REPLY_ALIVE status=0xcafe lmac=77.1446669970`；NVM v4 响应
468 字节，`ver=0x1135`、SKU `0x0f`、2x2 天线、MAC `04:33:c2:0a:39:99`。
阶段 A 关闭 MSI-X、改用 legacy `CSR_INT` 轮询，其余顺序严格按
`_iwl_trans_pcie_start_hw`/`iwl_trans_pcie_gen2_start_fw`。下一步是
PHY/MAC/BINDING + SCAN_REQ_UMAC v17。详见
`uefi/kernel/drivers/iwl/README.md`。

## 0. 结论先行

1. **目标机不是 9000 系列 PCIe 9560。** `8086:34F0 / 8086:0234` 在 Linux
   里映射到 `iwl_qu_medium_latency_mac_cfg`（`pcie/drv.c:482`），真机
   `CSR_HW_REV=0x00000332` 是 **Qu C0**（`iwl-csr.h:354`），RF 是
   **JF2**，固件是 **`iwlwifi-Qu-c0-jf-b0-77.ucode`，API 77**，
   走 **gen2 context-info** 启动。`DESIGN_INTEL9560.md` 第 0 节里的
   `iwlwifi-9000-pu-b0-jf-b0-46.ucode` / FH service channel / WFPM
   路线对这台机器不成立（`DEVICE_INTEL9560.md`、`PLAN_INTEL9560.md`
   的结论才是对的）。该文档的 CNVio 分层和基础施设分析仍可保留。
2. **不能整树 vendor。** 上游 iwlwifi 共 **281 个文件、181,703 行**；
   其中 `mvm/` 59k 行、`mld/` 27k 行、`dvm/` 28k 行，深度绑定
   mac80211/cfg80211/skb/workqueue/NAPI，裸机搬过来等于先实现半个
   Linux 网络栈。
3. **推荐做法**：寄存器与固件 ABI 头文件**原样引入**（约 4k 行）；
   gen2 transport 按上游逻辑**裁剪重写**（约 5–6k 行）；
   `mvm` 上层只作**参考**，自己写 “mvm-lite”（扫描约 2.5–3.5k 行，
   关联/数据面另计）。这样既能对齐硬件时序，又不会被 Linux 内核设施拖死。
4. 工程上真正的新增工作量在 transport 和中断/固件装载，不在 802.11
   本身；最后 20%（关联、WPA2、数据面）会比前 80% 更花时间。

### 清单速览

- **原样搬（寄存器/ABI，约 4k 行）**：`iwl-csr.h`、`iwl-fh.h`、`iwl-prph.h`、
  `pcie/iwl-context-info.h`、`cfg/22000.c` + `cfg/rf-jf.c`（裁成 `iwl_cfg.h`）、
  `fw/api/` 的 10 个左右头文件。
- **读懂后重写（transport，约 5k 行）**：`pcie/gen1_2/trans.c`、
  `trans-gen2.c`、`rx.c`、`tx.c`、`tx-gen2.c`、`pcie/ctxt-info.c`、
  `iwl-io.c`、`iwl-trans.c`、`iwl-drv.c`（只取 TLV）。
- **只作参考（不编译，约 2.5–3.5k 行自写）**：`mvm/fw.c`、`iwl-nvm-parse.c`、
  `utils.c`、`phy-ctxt.c`、`mac-ctxt.c`、`binding.c`、`scan.c`。
- **不要碰**：`dvm/`、`mld/`、`mei/`、`mvm/mac80211.c`、`mvm/rs.c`、
  `pcie/ctxt-info-v2.c`（gen3）、`cfg/` 其余文件、`mvm/tests/`、trace。

## 1. 设备事实（以此为准）

| 项目 | 值 | 依据 |
|---|---|---|
| BDF | `00:14.3` | 目标机 M0 |
| PCI ID | `8086:34F0`，sub `8086:0234`，rev `0x30` | 同上 |
| MAC | Qu C0，family **22000**，`gen2=true`，`mq_rx_supported=true` | `CSR_HW_REV=0x332`；`cfg/22000.c:79` |
| RF | JF2 / 9560，`iwl_rf_jf` | `CSR_HW_RF_ID=0x00105110`；`cfg/rf-jf.c` |
| 固件 | `iwlwifi-Qu-c0-jf-b0-77.ucode`，API 77，1,323,308 B | `cfg/rf-jf.c:14,95`；固件 TLV |
| BAR0 | 64-bit，16 KiB，`0x6013124000`（>4 GiB） | M0 实测 |
| 中断 | MSI-X 16 vectors，table/PBA 在 BAR0 `0x2000/0x3000` | M0 实测 |
| 启动路径 | `iwl_trans_pcie_gen2_start_fw()` → context-info → `UREG_CPU_INIT_RUN` | `pcie/gen1_2/trans-gen2.c:486` |

推论：

- 不使用 `cfg/9000.c`、`iwl-fw-load.c` 时代的 FH DMA 下载，也不需要
  WFPM/`FH_UCODE_LOAD_STATUS`。
- gen2 走 **MSI-X** 时不需要 gen1 的 ICT 合并表（`pcie/gen1_2/trans.c:3874`
  的 `msix_enabled` 分支）：内核只要求 MSI-X，可以整块砍掉 ICT/coalescing。
- 目标机历史代码已证明 ALIVE 能通（`PLAN_INTEL9560.md` 第 1 节，
  `status=0xcafe`），本次重写要复现并守住这个验收点。

## 2. 上游规模与“可直接搬”的边界

| 目录 | 文件 | 行数 | 处置 |
|---|---:|---:|---|
| `pcie/gen1_2/` | 6 | 12,664 | 裁剪重写（transport 主体） |
| `pcie/`（drv/ctxt-info/gen3） | 7 | 2,911 | 只取 `ctxt-info.c` + `iwl-context-info.h` |
| 核心（`iwl-trans.c`、`iwl-io.c`、`iwl-drv.c`…） | 33 | 13,908 | 取 `iwl-io.c`/`iwl-trans.c` 命令核心；TLV 自己写 |
| `mvm/` | 47 | 58,942 | 只作参考，不直接编译 |
| `mld/` | 63 | 26,884 | 不要（9560 走非 MLD 路径） |
| `dvm/` | 25 | 27,622 | 不要（22000 不支持 dvm） |
| `fw/api/` | 35 | 17,099 | 拷贝所需 ABI 头 |
| `cfg/` | 18 | 2,209 | 只取 `22000.c`、`rf-jf.c` |
| `mei/` | 8 | 4,149 | 不要（Bluetooth/ME） |

**许可**：`pcie/`、`mvm/`、`fw/api/`、`cfg/22000.c`、`cfg/rf-jf.c` 等
234 个文件是 `GPL-2.0 OR BSD-3-Clause` 双许可；可以按 **BSD-3-Clause**
把代码/结构体引入 Mini-OS，但必须保留 SPDX 与版权声明。`dvm/`、
`cfg/1000..6000.c`、`mvm/rs.c`、`iwl-devtrace*`、`mei/` 是
GPL-2.0-only，本方案不碰它们。固件 blob 按 Intel 固件许可单独分发，
不入库。

## 3. 三种移植路线

| 方案 | 做法 | 代价 | 结论 |
|---|---|---|---|
| A. 整树 + Linux shim | 把 `pcie/` 原样编译，补 skb/NAPI/workqueue/PCI/DMA | 至少 12.7k 行 pcie + 3k 行核心，再加 2–3k 行 shim，且要模拟 Linux 并发语义；裸机调试极难 | 不推荐 |
| B. 头文件原样 + transport 重写 + mvm-lite | 硬件时序对照上游逐函数翻译，上层只实现需要的命令 | A 阶段约 5–6k 行新代码，B 阶段再加 2.5–3.5k，可控 | **推荐** |
| C. 纯手写 | 已做过：23 文件 4.5k 行，到 ALIVE 后停在命令通路 | 猜测多、无 ABI 校验 | 不再继续 |

B 的关键是“**厂商 ABI 一行不改，内核粘合层全部自己写**”：
`struct iwl_cmd_header`、TLV、context-info、TFD/RBD 布局必须与上游
逐字节一致；而 `iwl_trans`、`skb`、工作队列这些可以完全不存在。

## 4. 阶段 A：从 probe 到 ALIVE + 首条命令

### 4.1 文件清单

| 上游文件 | 行数 | 取用内容 | 目标文件 | 裁剪后（估算） |
|---|---:|---|---|---:|
| `iwl-csr.h` | 660 | CSR/GP/中断寄存器、`CSR_HW_REV_TYPE_*` | `include/iwl_csr.h` | 660（原样） |
| `iwl-fh.h` | 735 | RBD/TFD/FH 队列布局与位域 | `include/iwl_fh.h` | 735（原样） |
| `iwl-prph.h` | 542 | PRPH 寄存器，`UREG_CPU_INIT_RUN` 等 | `include/iwl_prph.h` | 542（原样） |
| `pcie/iwl-context-info.h` | 197 | `struct iwl_context_info`（1792 B） | `include/iwl_ctxt.h` | 197（原样） |
| `iwl-config.h` + `cfg/22000.c` + `cfg/rf-jf.c` | 944 | `iwl_qu_medium_latency_mac_cfg`、JF、SMEM、队列数、API 77 | `iwl_cfg.h` | ~200 |
| `iwl-io.c` | 524 | `iwl_read32/write32`、PRPH 读写、NIC access | `iwl_io.c` | ~250 |
| `pcie/gen1_2/trans.c` | 4,273 | ownership/`prepare_card_hw`(:506)、APM、复位、MSI-X 分配/IVAR、队列分配、bus master、invalid TFD 初始化(:1928) | `iwl_pci.c` + `iwl_irq.c` | ~1,000 |
| `pcie/gen1_2/trans-gen2.c` | 654 | `gen2_apm_init`(:20)、`nic_init`(:252)、`start_fw`(:486)、`fw_alive`(:362)、stop | `iwl_boot.c` | ~350 |
| `pcie/ctxt-info.c` | 264 | `iwl_pcie_init_fw_sec`(:84)、`ctxt_info_init`(:163) | `iwl_ctxt.c` | ~250 |
| `pcie/gen1_2/rx.c` | 2,488 | `gen2_rx_init`(:1192)、RBD 分配/free、`rx_handle`、MSI-X handler(:2266) | `iwl_rx.c` | ~900 |
| `pcie/gen1_2/tx-gen2.c` | 1,434 | `txq_gen2_init`(:1147)、`gen2_enqueue_hcmd`(:1197)、doorbell | `iwl_tx.c` | ~400 |
| `pcie/gen1_2/tx.c` | 2,688 | 命令序号、`send_hcmd`/`send_hcmd_sync`、`hcmd_complete`、invalid TFD | `iwl_cmd.c` | ~450 |
| `iwl-trans.c` | 827 | `iwl_trans_send_cmd`(:313)、start_fw/fw_alive 入口 | `iwl_trans.c` | ~200 |
| `iwl-trans.h` | 1,292 | `iwl_host_cmd`/`iwl_rx_packet`/`iwl_rx_cmd_buffer`、状态位 | `include/iwl_trans.h` | ~700 |
| `fw/notif-wait.c` + `.h` | 135 + 97 | ALIVE/INIT_COMPLETE 通知等待 | `iwl_notif.c` | ~230（几乎原样） |
| `fw/img.h` | 281 | `fw_img`/`fw_desc`/段 | `include/iwl_fw_img.h` | ~150 |
| `iwl-drv.c` | 2,160 | 只取 TLV 解析、`fw_img`/段概念 | `iwl_fw.c` | ~500 |
| `fw/api/*.h` | — | 见 4.3 子集 | `fw_api/` | ~2,500（原样） |

合计新写 C 约 **5–6k 行** + 拷贝头约 **4k 行**；与已删除的
手写驱动（4,499 行）同一量级，但这次每条路径都有上游出处。

### 4.2 启动顺序（必须严格照做）

```text
pci_probe / BAR0 map / bus master
  -> prepare_card_hw（ownership，失败说明 AMT/固件占用）
  -> CSR_INT=0xFFFFFFFF，清 GP1 的 RFKILL/CMD_BLOCKED
  -> gen2_apm_init（电源/时钟）
  -> nic_config（mvm 侧：radio/XTAL 配置，见 mvm/ops.c:80）
  -> gen2_rx_init（只分配 RBD 表，不写 RFH）
  -> txq_gen2_init（cmd queue 0，32×256 B；context-info `cmd_queue_size=2`）
  -> shadow reg 使能
  -> ctxt_info_init（DRAM 镜像 + context info）
  -> 写 UREG_CPU_INIT_RUN
  -> 等 ALIVE（可轮询 RFH；旧代码已真机验证）
  -> ALIVE 后写 RFH_Q0_FRBDCB_WIDX_TRG，restock
  -> [unified ucode] INIT_EXTENDED_CFG_CMD(IWL_INIT_NVM)
     -> NVM_ACCESS_COMPLETE -> INIT_COMPLETE_NOTIF -> NVM_GET_INFO
```

注意：22000 family 是 **unified ucode**（`mvm/mvm.h:1612`），不走
INIT + RT 两段固件；`iwl_send_phy_cfg_cmd` 在 unified 下直接返回 0
（`mvm/fw.c:551`）。ALIVE 之后的 `INIT_EXTENDED_CFG_CMD` →
`NVM_ACCESS_COMPLETE` → `INIT_COMPLETE_NOTIF` 是扫描前的必经步骤
（`mvm/fw.c:645/666/684`），不要漏。

**教训（来自 PLAN_INTEL9560.md §3.3）**：kick 之前不要写 RFH 寄存器；
ALIVE 中断到来后必须 restock；命令队列只有分配、没有真正发过命令时，
不能宣称 transport 完成。

### 4.3 需要拷贝的固件 ABI 头（`fw/api/`）

阶段 A：`cmdhdr.h`（命令头）、`alive.h`（ALIVE 通知）、`txq.h`
（队列配置）、`commands.h`（命令 ID/组）、`system.h`
（`INIT_EXTENDED_CFG_CMD`）、`context.h`（`FW_CMD_ID_AND_COLOR`）。
阶段 B：`nvm-reg.h`、`phy.h`、`phy-ctxt.h`、`mac.h`、`mac-cfg.h`、
`binding.h`、`scan.h`、`datapath.h`。
阶段 C：`tx.h`、`rx.h`、`sta.h`（含 key 相关字段）。

不要整目录拷贝：`d3.h`、`location.h`、`power.h`、`coex.h`、`rs.h`、
`stats.h`、`debug.h`、`dbg-tlv.h` 与本阶段无关，且会把死代码带进来。

### 4.4 最容易踩的六个坑

1. **同步命令是一个全局状态位**：`STATUS_SYNC_HCMD_ACTIVE` + 等待队列，
   完成路径却埋在 RX 循环里（`tx.c:1624 iwl_pcie_hcmd_complete`）。
   裸机版把它换成“发命令 → 轮询 RX → 匹配 seq → 清标志”。
   `CMD_WANT_SKB` 会把 RX 页直接交给调用者，回收时必须还页。
2. **RX 缓冲是 512 × 4 KiB**（`num_rbds=IWL_NUM_RBDS_NON_HE`），
   `used_bd` 里是 **12-bit VID**（`rx.c:1473`），restock 以 8 为单位
   （`rx.c:282`）。单核版建议一次性预分配、不实现 Linux 的紧急分配器。
3. **invalid TFD 初始化**（`trans.c:1928`）：队列里每个 TFD 先指向
   一个 dummy 缓冲，否则设备会 fetch 全零 TFD 并卡住 SCD。
4. **通知等待先于 handler 表**：`iwl_notification_wait_notify()` 在
   `iwl_mvm_rx_common` 里先执行，ALIVE 靠 wait 对象而不是 handler 完成；
   `SCAN_COMPLETE_UMAC` 在 upstream 是 async，裸机可改成同步。
5. **固件 TLV 的 API/capa 必须解析**：命令版本（scan=17）、
   `PHY_CONTEXT_CMD` 版本、NVM 响应 v3/v4、`n_scan_channels` 都从
   TLV 来；全硬编码可以，但要用真固件核对。
6. **DMA/PRPH 约束**：context-info 不能跨 4 GiB、要 4 KiB 对齐
   （`ctxt-info.c:28`、`trans.c:3750`）；PRPH 访问要走
   `iwl_trans_grab_nic_access/release`（`trans.c:2307`），不能裸写。

## 5. 阶段 B：扫描（mvm 只作参考）

上游 `iwl_mvm_up()`（`mvm/fw.c:1355`）是完整设备初始化的“标准答案”，
但里面一半是 SAR/PPAG/SGOM/TAS/LED/RFI/PTP 等平台命令，扫描不需要。
最小可用序列：

| 步骤 | 上游参考 | 说明 |
|---|---|---|
| 发送命令/等响应 | `mvm/utils.c:21` `iwl_mvm_send_cmd`、`:57` `_pdu` | 换成自己的 `iwl_cmd_send_sync` |
| unified 初始化 | `mvm/fw.c:588` `iwl_run_unified_mvm_ucode` | `INIT_EXTENDED_CFG_CMD(IWL_INIT_NVM)` → `NVM_ACCESS_COMPLETE` → `INIT_COMPLETE_NOTIF` |
| TX 天线配置 | `mvm/fw.c:36` `iwl_send_tx_ant_cfg` | 简单命令，适合做“首条命令”验通 |
| NVM/信道 | `iwl-nvm-parse.c:2065` `iwl_get_nvm`（+ `:404` channel map） | `NVM_GET_INFO`；最小版也可先固定信道表 + MAC 从 CSR `0x380` 读 |
| PHY context | `mvm/phy-ctxt.c:272/319` | `PHY_CONTEXT_CMD`，2.4G 信道 |
| MAC context | `mvm/mac-ctxt.c:1398/1419` | `MAC_CONTEXT_CMD`，STA + mac index 0 |
| 绑定 | `mvm/binding.c:132` | `BINDING_CMD`（phy/mac/lmac/queue） |
| 扫描 | `mvm/scan.c:2830` `iwl_mvm_build_scan_cmd` → `:2618` `scan_umac_v17` | `SCAN_REQ_UMAC`（API 77 → cmd ver 17，`iwl_scan_req_umac_v17`） |
| 扫描完成 | `mvm/scan.c:3216/3294` | `SCAN_COMPLETE_UMAC`（upstream 是 async）、`SCAN_ITERATION_COMPLETE` |
| 辅助站 | `mvm/sta.c:2255` | 旧 station API 才需要，按固件能力决定 |
| 监管/MCC | `mvm/nvm.c:535` `iwl_mvm_init_mcc` | world 域；5 GHz 扫描前建议先做 |

**不要移植**：`mvm/mac80211.c`、`mvm/ops.c` 的回调表、`mvm/scan.c` 的
LMAC scan / scheduled scan / 6 GHz / MLO 分支、`mvm/rs.c`（GPL-only，
且 22000 用固件速率控制）。API 77 的扫描结构是 v17（属于
v14-and-above 家族），字段以 `fw/api/scan.h` 的 `iwl_scan_req_umac_v17`
为准；不要照抄 LMAC scan 或 6 GHz 的字段。

## 6. 阶段 C：关联与数据面（范围提醒）

`iwlwifi` 本身**不含** 802.11 认证/关联状态机和 WPA2 四次握手——那是
mac80211 + supplicant 的职责。Mini-OS 需要自己实现：

- 802.11 auth/assoc 请求与响应解析（host 发管理帧，固件透传）；
- `ADD_STA`（`mvm/sta.c`）在关联后安装 peer + 密钥；
- TX：802.3 → 802.11（含 QoS/LLC-SNAP）→ TFD 数据队列；
- RX：`RX_MPDU` 通知 → 802.11 头剥离/重排 → 802.3 → 现有 IP 栈；
- 加密：CCMP 由固件做，但 key 要通过 `ADD_STA`/key 命令下发；
- `netdev` 抽象，替换 `ip.c`/`arp.c` 对 e1000 的直接调用。

参考文件：`mvm/tx.c`、`mvm/rx.c`、`mvm/rxmq.c`、`mvm/sta.c`、
`mvm/link.c`，以及 `mvm/ops.c:1825` 的 RX 分发。这部分 **不建议**
在 A/B 之前动工。

## 7. Mini-OS 侧要先补的设施

| 位置 | 现状 | 需要补 |
|---|---|---|
| `arch/idt.c` | `isr_dispatch` 只计数 + EOI | 向量注册表 `irq_register(vector, fn, arg)`，MSI-X 向量可挂 handler |
| `arch/apic.c` | 单向量 MSI-X 自检 | 多向量编程/屏蔽/EOI + IVAR cause→vector 映射；A/B 阶段可先全部轮询 |
| `bus/pci.c` | 只扫 bus 0、按 34F0 找设备 | 通用 `pci_find(vendor, device, subvendor, subdevice)`、bus master、cap 遍历 |
| `mm/dma.c` | 低 4 GiB、物理=虚拟、页对齐 | 够用；补 `dma_alloc_coherent` 语义封装与 barrier 注释 |
| `mm/mmio.c` | 2 MiB PCD 映射 | 够用；BAR0 16 KiB 在 2 MiB 页内 |
| `boot/bootx64.c` | 已加载 `WIFI9.UC`（≤8 MiB）到低 4 GiB | 固件文件名固定 8.3；构建时把 `iwlwifi-Qu-c0-jf-b0-77.ucode` 复制成 `WIFI9.UC` |
| `kernel/kernel.c` | probe 完就 halt | 增加 `iwl_probe()` 与轮询/中断服务循环；A/B 阶段可用 `iwl_poll()` |
| `build.sh` | 手工列举源文件 | 加入 `drivers/iwl/*.c` 与 `-I drivers/iwl` |
| `lib/log` | 16 KiB 缓冲、同步输出 | 固件启动日志量大，改为环形缓冲 + 分级 |

固件获得：当前 WSL 的 `/lib/firmware` 里没有 Qu 固件，需要
`apt install linux-firmware`（或从 linux-firmware 仓库取）后确认
`iwlwifi-Qu-c0-jf-b0-77.ucode` 存在；仓库不提交二进制。

## 8. 里程碑与验收

| 阶段 | 内容 | 验收 |
|---|---|---|
| A1 | 原样头 + transport 重写：BAR/APM/ownership/RX/TX/context-info/kick | 目标机 `REPLY_ALIVE status=0xcafe`，无 SW_ERR |
| A2 | host command 闭环（先用 `TX_ANT_CONFIGURATION`） | 命令有 response，seq/group 正确，超时可诊断 |
| A3 | unified 初始化 + `NVM_GET_INFO` | `INIT_COMPLETE` 到达，能打印 MAC/信道信息 |
| B1 | PHY/MAC/BINDING + scan | 收到 `SCAN_COMPLETE_UMAC`，打印 ≥1 个 SSID/BSSID/RSSI |
| B2 | MAC 地址 + 信道/监管收敛 | 与 Windows 侧 `ipconfig /all` 的 MAC、可见 AP 列表一致 |
| C1 | auth/assoc + ADD_STA | 关联成功，固件上报关联完成 |
| C2 | WPA2 四次握手 + key 下发 | 能 ping 网关（需 DHCP 或静态 IP） |
| C3 | netdev + IP 栈接入 | ARP/ICMP/TCP 在 Wi-Fi 上跑通 |

排序上 A1 是唯一有真机证据支撑的阶段；A2 之后每一步都要在目标机
冷启动验证，失败即停（不要热复位，见 PLAN 风险 4）。

## 9. 风险与注意事项

1. **设备身份**：任何“9560 就是 9000”的说法都会把代码带偏；以
   `CSR_HW_REV/CSR_HW_RF_ID` 和固件 TLV 为准，PCI ID 只用于匹配。
2. **中断模型**：Linux 按 `min(cpus+2,16)` 申请 MSI-X 向量并由向量数推出
   `num_rxqs`（`trans.c:1572`）；只申请 1 个向量会得到 `num_rxqs=0`。
   Mini-OS 要么申请 2 个，要么直接把 `num_rxqs` 硬编码为 1 并把所有
   cause 映射到向量 0。单核、轮询是合理裁剪，但要确认固件不要求
   RSS/多队列配置。
3. **DMA 地址**：设备支持 64-bit，但 Mini-OS 只分配低 4 GiB；这是
   合法的 32-bit DMA 地址，不需要改页表。上下行都要 `mfence/sfence`。
4. **固件版本**：API 77 是 22000/JF 的唯一版本（min=max=77）。换
   固件文件名/版本前先改 `iwl_cfg.h`，不要运行时猜。
5. **许可**：拷贝头文件保留 SPDX；不要把 GPL-only 的 `mvm/rs.c`、
   `dvm/`、trace 混进来。固件单独分发。
6. **参考代码版本**：`pcie/gen1_2/` 是 6.17 的新目录布局，和网上
   多数 `pcie/trans.c` 的文章路径不同；以本地树为准并记录版本。
7. **旧代码**：`e345992^` 里有已真机跑到 ALIVE 的手写实现，可作为
   A1 的对照（建议打 tag `iwl-alive-ref` 再继续），但它不是移植基线。

## 10. 建议目录

```text
uefi/kernel/drivers/iwl/
├── include/
│   ├── iwl_csr.h        # 原样（SPDX 保留）
│   ├── iwl_fh.h         # 原样
│   ├── iwl_prph.h       # 原样
│   ├── iwl_ctxt.h       # 原样
│   └── iwl_cfg.h        # 从 22000.c/rf-jf.c 裁剪
├── fw_api/              # fw/api 子集，原样
├── iwl_io.c             # CSR/PRPH 访问
├── iwl_pci.c            # probe/ownership/APM/reset
├── iwl_irq.c            # MSI-X + RX 中断
├── iwl_boot.c           # gen2 start_fw/alive
├── iwl_ctxt.c           # context-info/DRAM 镜像
├── iwl_rx.c             # RBD ring + 通知解析
├── iwl_tx.c             # TFD/命令队列
├── iwl_cmd.c            # 发送/等待/序号
├── iwl_fw.c             # TLV 解析
├── iwl_cfg.c            # 设备匹配与初始化顺序
├── iwl_mvm.c            # mvm-lite：NVM/PHY/MAC/BINDING
└── iwl_scan.c           # SCAN_REQ_UMAC/结果
```

## 11. 关键函数索引（上游 v6.17.3）

| 功能 | 位置 |
|---|---|
| 34F0 → Qu 配置 | `pcie/drv.c:482` |
| Qu 配置定义 | `cfg/22000.c:79` |
| JF 固件名/API | `cfg/rf-jf.c:14-16,95` |
| ownership | `pcie/gen1_2/trans.c:506` `iwl_pcie_prepare_card_hw` |
| gen2 APM | `pcie/gen1_2/trans-gen2.c:20` |
| gen2 NIC init | `pcie/gen1_2/trans-gen2.c:252` |
| gen2 start_fw | `pcie/gen1_2/trans-gen2.c:486` |
| fw alive | `pcie/gen1_2/trans-gen2.c:362` |
| fw 段/context info | `pcie/ctxt-info.c:84,163` |
| RX 初始化 | `pcie/gen1_2/rx.c:1192` |
| MSI-X handler | `pcie/gen1_2/rx.c:2266` |
| 命令入队 | `pcie/gen1_2/tx-gen2.c:1197` |
| 发送命令核心 | `iwl-trans.c:313` |
| ALIVE 等待 | `mvm/fw.c:295` |
| unified 初始化 | `mvm/fw.c:588` |
| 设备 up 序列 | `mvm/fw.c:1355` |
| nic_config | `mvm/ops.c:80` |
| 扫描命令 | `mvm/scan.c:2618,2830` |
| NVM 获取 | `iwl-nvm-parse.c:2065` |
| 监管/MCC | `mvm/nvm.c:535` |
| RX 分发 | `mvm/ops.c:1825` |
| invalid TFD | `pcie/gen1_2/trans.c:1928` |
