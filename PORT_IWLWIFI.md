# iwlwifi A+B 精简移植计划

目标：把 Linux `iwlwifi` 中 Qu C0 / JF (34F0 + 8086:0234) 的 gen2
STA 路径裁剪移植到 Mini-OS，不再继续在实验驱动上逐条猜命令。

范围只做 A+B：

- **A：transport / firmware boot**
  - PCIe BAR、APM、radio config
  - context-info + DRAM 固件映像
  - RFH RX 队列
  - TFD TX / host command 队列
- **B：最小命令/通知层**
  - host command 发送、response/notification 等待
  - NVM access
  - PHY / MAC context
  - scan 请求与 scan 结果

不做：Bluetooth、AP/P2P、802.11ax、电源管理、debugfs、trace、
WPA2 supplicant、TCP/IP。

## 源基线

Linux `drivers/net/wireless/intel/iwlwifi`，当前 master（2026-11）。
涉及文件：

| Linux 文件 | 用途 | 处理 |
|---|---|---|
| `pcie/trans.c` | PCIe、APM、中断、DMA | 裁剪 |
| `pcie/trans-gen2.c` | gen2 start_fw / fw_alive | 裁剪 |
| `pcie/ctxt-info.c` | context-info、DRAM 映像 | 移植 |
| `pcie/rx.c` | RFH RX | 裁剪 |
| `pcie/tx.c` | TFD 队列 | 裁剪 |
| `pcie/tx-gen2.c` | host command 入队 | 移植 |
| `pcie/iwl-csr.h`、`iwl-fh.h`、`iwl-prph.h` | 寄存器 | 抄常量 |
| `fw/api/*.h` | 命令/通知 ABI | 抄结构 |
| `mvm/fw.c`、`mvm/mac-ctxt.c`、`mvm/scan.c` | B 阶段命令 | 裁剪 |

Linux 代码是 GPL-2.0；移植部分按 GPL-2.0 分发。

## 目录

```text
uefi/kernel/drivers/iwl/port/
  iwl_port.h          # Linux 兼容类型/常量/最小 shim 声明
  iwl_port_pci.c      # probe、BAR、APM
  iwl_port_ctxt.c     # context-info + 固件 DRAM
  iwl_port_rx.c       # RFH
  iwl_port_tx.c       # TFD / host command
  iwl_port_cmd.c      # B 阶段命令
  iwl_port_scan.c     # scan 子集
```

旧的 `iwl_gen2.c`、`iwl_tx.c`、`iwl_rx.c` 保留为参考；port 层编译通过并
在 QEMU 无设备路径回归后，再切换 `kernel.c` 调用。

## 兼容层

不复制 Linux 的 `struct iwl_trans` 全家桶；只保留数据流需要的字段，
用 Mini-OS 已有设施实现：

- `dma_alloc/dma_free` → coherent DMA
- `iwl_read32/iwl_write32` → BAR0 MMIO
- `delay_us/ms` → PIT
- `klog` → 串口/framebuffer/NVRAM
- 固定数组代替 `kzalloc`（启动期单实例）
- 自旋锁：单核，先不加

## 里程碑

### A1：context-info 和固件映像

- 从 TLV 19 取 LMAC/UMAC/paging，按 Linux `iwl_pcie_init_fw_sec()` 复制。
- `struct iwl_context_info` 的字段/大小与 Linux 一致（1792 B）。
- `cmd_queue_addr`、`cmd_queue_size=TFD_QUEUE_CB_SIZE(32)=2`。
- RX RBD free/used/status。
- 验收：ALIVE；`CSR_INT` 不再有无原因 SW_ERR。

### A2：host command

- TFD 32 项、256 B；first-TB 20 B 数据 / 64 B 步长。
- 未使用 TFD 用 invalid 命令初始化。
- `HBUS_TARG_WRPTR` doorbell。
- 清 `CSR_UCODE_DRV_GP1_CLR` 的 RFKILL/CMD_BLOCKED。
- 验收：NVM_ACCESS_CMD 有 response。

### B1：notification

- 统一 RX 包解析（cmd/group/sequence/payload）。
- 通用 `wait_for_response(cmd, group, timeout)`。
- 验收：NVM response、PHY cfg response。

### B2：scan

- `SCAN_REQ_UMAC` / `SCAN_UMAC_NTFY`，单次被动/主动 scan。
- 验收：目标机返回至少一个 BSS。

## 当前状态

A 阶段代码已接入运行时路径：

- `port/iwl_port_start.c` 串起 PCI/APM/bus master、GP1 清除、固件解析、
  radio config、RX 表、TX TFD、context-info、kick 和 ALIVE。
- `port/iwl_port_tx.c`、`port/iwl_port_ctxt.c` 已按 Linux 结构实现。
- RX 表复用已有的 gen2 RX 实现（`iwl_rx_prepare`/`iwl_rx_dma`），
  RFH 配置仍交给固件，符合 Linux `iwl_pcie_gen2_rx_init()`。
- `kernel.c` 已从 `iwl_gen2_probe()` 切到 `iwl_port_probe()`。
- 构建 251452 字节，SHA256
  `515247f8b4e4e4160f9dc59d0d5730e82d33d21f7e2999c85ad53acb0be2c0a7`；
  QEMU 无 34F0 回归通过；已写目标 U 盘。
- A2 的 SMEM 命令已通过 port TFD 队列发出，但目标机尚未启动验证；
  因此 A 的“真机 ALIVE + 首条命令响应”验收仍待目标机。
