# Mini-OS iwlwifi (Qu C0 / “9560 CNVi”) — bring-up stage A

目标设备：`8086:34F0` subsystem `8086:0234`，Qu C0（family 22000、gen2、
`CSR_HW_REV=0x332`），RF JF2，固件 `iwlwifi-Qu-c0-jf-b0-77.ucode`（API 77）。

本目录是按 Linux `drivers/net/wireless/intel/iwlwifi`（v6.17.3）裁剪重写的
gen2 transport，**不是**整体移植：寄存器与固件 ABI 头保持原样，粘合层
（DMA、轮询、日志）使用 Mini-OS 自己的设施。

## 当前范围（A1）

```text
iwl_probe()
  -> PCI/BAR0、关闭 MSI-X、memory + bus master
  -> iwl_fw_parse()：TLV（PHY_SKU/FW_VERSION/SEC_RT）
  -> iwl_hw_start()       == _iwl_trans_pcie_start_hw()
       prepare_card_hw -> clear_persistence -> sw_reset
       -> 22000 power gating -> iwl_pcie_apm_init()
       -> enable_rfkill_int
  -> iwl_start_fw()       == iwl_trans_pcie_gen2_start_fw()
       prepare_card_hw -> enable_rfkill_int -> 清中断/关中断
       -> 检查 rfkill -> 清 GP1 -> gen2_apm_init
       -> nic_config（radio） -> gen2_rx_init（含 coalescing）
       -> txq_gen2_init -> shadow regs -> ctxt_info_init（mask+BA）
       -> iwl_pcie_set_ltr -> UREG_CPU_INIT_RUN -> 可选 IML 自旋
  -> 轮询 CSR_INT.ALIVE -> RFH restock -> 解析 REPLY_ALIVE
```

尚未实现：host command 发送/响应（A2）、NVM/PHY/MAC context、扫描（B）、
802.11 数据面。

## 文件

| 文件 | 来源/职责 |
|---|---|
| `include/iwl_csr.h`、`iwl_fh.h`、`iwl_prph.h`、`iwl_ctxt.h` | 上游头文件，仅改 include |
| `fw_api/*.h` | 命令 ABI（cmdhdr/alive/txq/commands/system/context） |
| `iwl_compat.h` | 内核类型/位操作 shim（u8..u64、BIT、FIELD_PREP、`__le*`） |
| `iwl_cfg.c/.h` | `iwl_qu_medium_latency_mac_cfg` + JF 参数 |
| `iwl_fw.c` | TLV 解析、段切分 |
| `iwl_pci.c` | ownership、APM、reset、PRPH 访问 |
| `iwl_ctxt.c` | context-info、DRAM 映像、CPU kick |
| `iwl_rx.c` | RBD/used-BD/status 环、ALIVE 解析 |
| `iwl_tx.c` | TFD 命令队列 |
| `iwl_probe.c` | 初始化顺序与日志 |

## 目标机验证要点

1. 构建时把 `iwlwifi-Qu-c0-jf-b0-77.ucode` 复制为 ESP 的
   `EFI/MINIOS/WIFI9.UC`（loader 只接受 8.3 名称，上限 8 MiB）。
2. 期望日志顺序：
   `IWL: 00:14.3 BAR0=... rev=0x00000332` → `IWL: sections lmac=.. umac=.. paging=..`
   → `IWL: ctxt info @...` → `IWL: ALIVE interrupt cause=...`
   → `IWL: ALIVE status=0xcafe lmac=77.x`。
3. 失败时记录 `CSR_INT`、`CSR_GP_CNTRL`、`CSR_HW_IF_CONFIG` 与最后一个
   `IWL:` 日志；不要热复位，冷启动回 Windows。
4. QEMU 没有 34F0，只能验证“无设备跳过”和平台回归；真机才能验证
   ownership/APM/context-info/ALIVE。

## 与 Linux 的差异（有意为之）

- 单 RX 队列、单 MSI-X 向量都不使用：阶段 A 用 legacy `CSR_INT` 轮询。
- 不做 NAPI、workqueue、RSS、ICT、gen3、WoWLAN、debugfs、trace。
- `dma_alloc()` 返回低 4 GiB 的恒等映射地址，物理地址即虚拟地址。
- 命令等待将用轮询实现（A2），不使用 waitqueue。

## 许可

`include/` 与 `fw_api/` 下的文件来自 Linux iwlwifi（v6.17.3），保留原始
`SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause` 与 Intel 版权声明；
本目录的移植源码（`iwl_*.c`、`iwl_*.h`）是这些文件的衍生作品，同样按
双许可发布，实际使用 **BSD-3-Clause** 选项。完整条款见同目录 `LICENSE`。

上游中 `dvm/`、`mvm/rs.c`、`iwl-devtrace*`、`mei/` 等是 GPL-2.0-only，
本移植没有引用，也不要直接拷贝进来。

固件 `iwlwifi-*.ucode` 受 Intel 固件许可约束，**不入库**；`mkdisk.sh`
只在本机构建时把它放进 U 盘镜像。
