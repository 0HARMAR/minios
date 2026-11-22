# Intel Wi-Fi bring-up 计划

## 1. 当前结论

目标机 Wi-Fi：

```text
Windows: Intel(R) Wireless-AC 9560
PCI:     8086:34F0, subsystem 8086:0234, rev 0x30
MAC:     Qu C0 (CSR_HW_REV=0x00000332), gen2, family 22000
RF:      JF2 / 9560
固件:    iwlwifi-Qu-c0-jf-b0-77.ucode, API 77
```

它**不是** 9000 PCIe 9560。Linux 对 `34F0` 的 `mac_cfg` 是
`iwl_qu_medium_latency_mac_cfg`（`gen2=true`），RF 配置由
`IWL_DEV_INFO(iwl_rf_jf, ...)` 覆盖为 JF2。之前按 9000/FH DMA 写的路径
不适用于这台机器。

### 已完成

- UEFI 启动链、BootInfo、内存映射、GOP、串口；
- PCI bus 0 枚举、BAR0 映射、MSI/MSI-X capability；
- IDT、Local APIC、LAPIC timer、MSI-X 自检；
- 页分配器、DMA 分配器；
- ACPI RSDT/MADT/MCFG；
- 目标 9560 的 PCI ownership、APM 初始化、NIC access；
- Qu C0/JF 固件 TLV 解析；
- gen2 context-info 启动：DRAM 镜像、context info、CPU kick；
- RFH RX 表、ALIVE 轮询、ALIVE 中断后的 WPTR restock；
- 目标机收到 `REPLY_ALIVE`：`status=0xcafe`，LMAC `77.1856988491`。

### 当前目标机验证

```text
IWL: gen2 CPU kicked; waiting for ALIVE
IWL: ALIVE/RX interrupt cause=0x00000001
IWL: RFH restock wptr=56
IWL: Rx packet len=148 cmd=0x01 group=0 seq=0xc000
IWL: ALIVE status=0xcafe lmac=77.1856988491 type=1 subtype=0
IWL: ALIVE received after 1 ms
IWL: gen2 ALIVE complete
```

日志：`uefi/build/gen2-alive-target.log`（10376 字节）。

---

## 2. 当前代码结构

```text
uefi/kernel/drivers/iwl/
├── iwl_csr.h        CSR、PRPH、CSR_INT 位
├── iwl_trans.c/h    BAR0、PCI command、CSR 读写、NIC access
├── iwl_apm.c/h      ownership、APM init/stop、NIC access
├── iwl_gen2.c/h     Qu gen2 context-info 启动
├── iwl_ctxt.h       context-info ABI
├── iwl_rx.c/h       RFH RBD 表、ALIVE 轮询、restock
├── iwl_fw_load.c/h  旧 9000 FH 路径（保留，不调用）
└── iwl_wfpm.c/h     旧 9000 WFPM 实验（保留，不调用）
```

实际调用顺序：

```text
mmio_probe
  -> iwl_apm_probe          # ownership + APM
  -> irq_probe              # IDT/LAPIC/MSI-X
  -> mem_selftest           # 页/DMA
  -> iwl_gen2_probe         # RFH 表 -> context info -> kick -> ALIVE
  -> acpi_probe
  -> halt
```

`iwl_gen2_probe()` 不再调用 `iwl_fw_load_probe()`；9000 的 FH service
channel、`FH_UCODE_LOAD_STATUS`、WFPM claim 都不是 Qu gen2 的启动路径。

---

## 3. gen2 启动实现要点

### 3.1 固件解析

Qu 固件：

```text
iwlwifi-Qu-c0-jf-b0-77.ucode
1323308 bytes
TLV 从 0x50 开始，179 个 TLV
type 19 (SEC_RT): 48 项
separator: index 12 = 0xFFFFCCCC
           index 27 = 0xAAAABBBB
LMAC=12, UMAC=14, paging=20
```

每段复制到独立 `dma_alloc` 块，按 LMAC/UMAC/paging 填
`context_info.dram.lmac_img/umac_img/virtual_img`。

### 3.2 context info

```text
CSR_CTXT_INFO_BA = 0x40
UREG_CPU_INIT_RUN = 0xA05C44
struct iwl_context_info = 1792 bytes
version_size = 1792 / 4 = 448
control_flags = TFD_FORMAT_LONG | (6 << 4) | (4 << 9) = 0x960
free_rbd_addr/used_rbd_addr/status_wr_ptr = RX 表物理地址
cmd_queue_addr = 命令队列 DMA
cmd_queue_size = TFD_QUEUE_CB_SIZE(256) = 5
```

当前命令队列已是真实的 64 KiB TFD 队列（256 × 256 B），
context-info 指向它；但还没有发送 host command。下一步先发一条
最小命令并等待响应，再进入 scan。

### 3.3 RFH 与 ALIVE

- gen2 的 `iwl_pcie_gen2_rx_init()` 只分配 RX 表，不写 RFH；
- 主机预置 56 个 RBD，`ready_count & ~7 = 56`；
- context-info kick 后固件自己配置 RFH；
- `CSR_INT_BIT_ALIVE` 到来后，主机写 `RFH_Q0_FRBDCB_WIDX_TRG`
  （MMIO `0x1c80`）为 56；
- 固件把 ALIVE 包写入 ring，`closed_rb_num` 前进；
- 解析 `len_n_flags`、`iwl_cmd_header`、`REPLY_ALIVE`，检查 `0xcafe`。

关键教训：**不要在 kick 前写 RFH 寄存器**；提前配置会改变固件看到的
初始状态。也不需要在 ALIVE 前抓 NIC access 去操作 PRPH。

---

## 4. 下一步：固件命令通路

### 4.1 命令队列与第一条 host command

已分配真实 TFD 队列：

- 256 项 × 256 B = 64 KiB，256 字节对齐；
- context-info `cmd_queue_addr` 指向 TFD 基址，`cmd_queue_size=5`；
- 队列为空，尚未 ring doorbell。

下一步：

- 分配命令缓冲，填 TFD 的 TB0；
- 写 `HBUS_TARG_WRPTR`；
- 等待固件响应，确认命令通路。

验收：

```text
IWL: gen2 TX TFD queue ready ...
IWL: command queued
IWL: command response received
```

### 4.2 最小命令/通知闭环

- 命令头 `cmd/group/seq`；
- 等待 `REPLY_ALIVE` 的 response；
- 处理固件通知（至少打印 cmd/group/len）；
- 不实现扫描前，先保证命令通路稳定。

### 4.3 扫描与关联

1. 读取 `NVM_GET_INFO` / 固件能力；
2. `SCAN_REQ`，解析 scan 结果；
3. 开放网络 auth/assoc；
4. WPA2（后续）；
5. 802.11 数据面和 IP。

---

## 5. 测试矩阵

| 环境 | 能验证 | 不能验证 |
|---|---|---|
| QEMU + OVMF，无 34F0 | 平台回归、无设备跳过、固件解析 | APM、context info、RFH、ALIVE |
| 目标机 Lenovo 81YJ | PCI/APM、context info、RFH、ALIVE、固件命令 | 其他平台/BIOS |
| 目标机冷启动 | Wi-Fi 恢复、NVRAM 日志持久化 | 热重启路径 |

每次目标机测试后：

1. 读 `MiniOSLog`，按第一个 `\0` 截断；
2. 检查 `ALIVE status=0xcafe`；
3. 若失败，记录 `CSR_INT/FH_INT/closed/read/GP1/GP2`；
4. 测试失败后冷启动回 Windows，避免 9560 留在半初始化状态。

---

## 6. 风险

1. **设备身份**：Windows 名称是 9560，但 MAC 是 Qu C0；不要再按
   9000/9560 PCIe 配置改代码。
2. **RFH 提前配置**：会在 ALIVE 前破坏固件初始化；当前已移除。
3. **ALIVE 包不前进**：通常是 ALIVE 中断后没有 restock/WPTR；当前已修。
4. **warm reset 丢 Wi-Fi**：内核不自动 warm reset；失败即 halt，冷启动恢复。
5. **命令队列尚未使用**：TFD 队列已分配，但还没有发 host command；
   ALIVE 能过不代表命令通路可用。

---

## 7. 提交规范

- 提交信息用功能描述，不出现 `M2a/M2b/M2c` 这类里程碑前缀；
- 一个提交只做一件事；
- 不提交构建产物、U 盘镜像、个人照片；
- 目标机日志可以放在 `uefi/build/` 作为本地验证材料，但不进入提交。

当前建议提交信息：

```text
iwlwifi: boot Qu gen2 firmware via context info
```
