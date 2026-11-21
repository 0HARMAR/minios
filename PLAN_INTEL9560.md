# Intel 9560 后续实施计划（M2–M5）

> 状态：M0 与 M1a–M1d 已完成；目录已按 `arch/bus/fw/lib/mm/acpi/selftest/drivers` 整理；
> M2a 已完成 QEMU + 目标机验证（`fw/iwl_fw.c` 解析 REGULAR/INIT，无设备访问）；
> M2b 已通过 QEMU 无设备路径和目标机真机验证（`MiniOSLog` 8513 字节）；
> M2c 代码已实现并通过 QEMU 无设备路径，目标机首次运行发现 extended-address
> 超时，修复 `LMPM_CHICK` 后正在目标机复测。
>
> 设计依据：[DESIGN_INTEL9560.md](DESIGN_INTEL9560.md)。实现分支：`wifi-bringup`。

## 1. 当前基线

### 1.1 目标机实测

| 项目 | 值 |
|---|---|
| 机器 | Lenovo 81YJ，i5-1035G1，16 GB，UEFI（Secure Boot 关闭） |
| Wi-Fi | `00:14.3`，`8086:34f0`，subsystem `8086:0234`，rev `0x30` |
| BAR0 | 64-bit non-prefetchable，16 KiB，`0x6013124000`（4 GiB 以上） |
| MSI-X | 16 vectors，table BIR0 offset `0x2000`，PBA BIR0 offset `0x3000` |
| CSR 实测 | `CSR_HW_REV=0x00000332`，`CSR_GP_CNTRL=0x08040000` |
| ACPI | RSDP rev 0（ACPI 1.0），RSDT 27 项，无 XSDT；M2a 真机日志中未见 MADT/MCFG |
| 固件 | `iwlwifi-9000-pu-b0-jf-b0-46.ucode`，API 46，1,519,568 字节 |

> 目标 RSDT 缺 MADT/MCFG 时，M1b 仍用 MSR 直接访问 APIC，PCI 配置走 CF8/CFC；
> M2c/M3 不能依赖 ECAM/MCFG。MADT/MCFG 缺失原因留待 M4 前复核。

### 1.2 已完成的代码

- M0：PCI/firmware 侦察、BAR/MSI-X capability、TLV 头、`MiniOSLog` UEFI 变量。
- M1a：BAR0 高地址 PCD 映射、CSR 读取、高 RAM 映射自测（`mmio_probe`）。
- M1b：IDT/异常、Local APIC、LAPIC timer、9560 MSI-X 编程（`irq_probe`）。
- M1c：4 GiB 以下物理页位图分配器、DMA 分配器（`mm/page`、`mm/dma`、`mem_selftest`）。
- M1d：RSDP→RSDT/XSDT、MADT、MCFG（`acpi/acpi.c`）。
- M2a：`fw/iwl_fw.c` 只读解析，QEMU 与目标机均验证（目标机 `MiniOSLog` 7510 字节）。
- M2b：`drivers/iwl/iwl_csr.h`、`iwl_trans.c/h`、`iwl_apm.c/h`；
  `arch/delay.c/h`；QEMU 与目标机均验证（ownership、APM、NIC access）。
- M2c：`drivers/iwl/iwl_fw_load.c/h`；INIT 经 FH service channel 9 下载；
  目标机首次运行在 section 0 超时，已补 `LMPM_CHICK` 扩展地址位和
  `CSR_INT_MASK`，等待复测结果。
- 目录整理：commit `3d8ebca`。

### 1.3 目标机验证方式

每个阶段都复用 UEFI Runtime Services 的 `SetVariable` 写 `MiniOSLog`（GUID
`{4d304f53-0001-4d30-9a4b-4d304c4f4731}`），重启 Windows 后从 NVRAM 读出。
不依赖拍照，也不要求内核有 USB/FAT 驱动。

---

## 2. 目录规划

M2 起把 9560 设备/传输代码放到 `drivers/iwl/`，通用基础设施留在现有目录：

```text
uefi/kernel/
├── kernel.c                 # 入口、GOP 控制台、klog
├── start.S / kernel.lds
├── font8x16.h
├── arch/
│   ├── apic.c/h             # Local APIC、LAPIC timer、vector/EOI
│   ├── idt.c / isr.h
│   ├── io.h
│   └── msix.c/h             # 新增：通用 MSI/MSI-X 表管理
├── bus/
│   └── pci.c/h              # config、BAR、capability
├── fw/
│   ├── fw.c/h               # TLV 容器 dump
│   └── iwl_fw.c/h           # 9000 固件 REGULAR/INIT section 解析
├── drivers/iwl/             # 新增
│   ├── iwl_csr.h            # CSR/PRPH/FH 常量（注明上游来源/许可）
│   ├── iwl9000.c/h          # 设备生命周期、APM/reset、MAC 配置
│   ├── iwl_trans.c/h        # NIC access、FH DMA、TX/RX ring
│   ├── iwl_fw_load.c/h      # section 下载、load status、ALIVE
│   ├── iwl_rx.c/h           # RFH/ICT/通知队列
│   └── iwl_cmd.c/h          # 命令队列、序号匹配、超时
├── lib/
│   ├── log.h
│   └── uefi_log.c/h
├── mm/
│   ├── memmap.c/h
│   ├── mmio.c/h
│   ├── page.c/h
│   └── dma.c/h
├── acpi/
│   └── acpi.c/h
└── selftest/
    ├── mmio_probe.c/h
    ├── irq_probe.c/h
    └── mem_selftest.c/h
```

规则：

- 通用能力（MMIO、DMA、MSI-X、PCI）不写 9560 特有逻辑。
- 9000 固件命令/队列/通知只放在 `drivers/iwl/`。
- 端口/寄存器常量集中到 `iwl_csr.h`，逐项注明上游文件名，禁止无来源的 offset。
- 不再使用 `m1a`/`m2a` 这类里程碑文件名。

---

## 3. M2：设备启动与 `FW_ALIVE`

M2 的完成标准是：**9560 固件真正启动、发出 ALIVE、主机能发一条命令并收到回复**。
M2 不实现扫描/关联/802.11。

### M2a：固件 section 解析（已完成）

工作：

- 解析 TLV `SEC_RT`（19）与 `SEC_INIT`（20）；
- 每个 TLV 数据的前 4 字节是设备目标地址（对应上游
  `struct fw_sec_parsing { __le32 offset; const u8 data[]; }`）；
- 建立 `struct iwl_fw_image`（section 地址、长度、数据指针）；
- 只读，不写设备寄存器；
- 日志输出 REGULAR/INIT 的 section 数、地址、长度、CPU/分页分组；
- `0xFFFFCCCC`（CPU1/CPU2 separator）和 `0xAAAABBBB`（non-paged/paging separator）只标记边界，不当作代码。

验收：

- QEMU/目标机日志出现 REGULAR 13 个 TLV（4 CPU1 + 4 CPU2 + 2 paging + 3 个 separator），INIT 9 个 data section；
- 地址/长度与固件 TLV 一致；
- 无设备写入、无异常。

### M2b：设备所有权、reset、APM 初始化

状态：已完成；QEMU（无 9560）跳过路径和目标机真机均通过。

工作：

- `iwl_dev_open()`：只匹配 `8086:34f0/0234`，只使能 PCI memory，
  映射 BAR0（64-bit，4 GiB 以上），读 `CSR_HW_REV`；bus master 留到 M2c；
- `iwl_prepare_card_hw()`：写 `CSR_HW_IF_CONFIG_REG_PCI_OWN_SET` 轮询，
  成功后写 `CSR_MBOX_SET_REG_OS_ALIVE`；失败则 disable link PM、置 WAKE_ME，
  最多 10 轮重试；
- 失败回滚：stop master（`CSR_RESET_STOP_MASTER`/`MASTER_DISABLED`）、
  SW reset（`CSR_RESET_SW_RESET`，轮询自清），再 prepare；
- `iwl_apm_init()`：L1A no L0S、HPET mem、HAP_WAKE、GIO L0S disable，
  然后置 `GP_CNTRL_INIT_DONE` 并轮询 `MAC_CLOCK_READY`；
- 初始化完成后才 grab/release NIC access（`MAC_ACCESS_REQ`），
  并校验 `CSR_HW_REV`/`MAC_CLOCK_READY`/`INIT_DONE`；
- 本阶段 APIC timer 尚未初始化，使用 `arch/delay.c` 的 PIT channel 2
  有界轮询；不使用无界忙等；
- DMA mask 语义留到 M2c 的 DMA 分配器统一处理（当前只保证 BAR/CSR 路径）。

验收：

- QEMU：`IWL: 9560 not present; M2b skipped`，平台其余探测不受影响；
- 目标机实测：`IWL: 9560 00:14.3 ...`、`IWL: ownership ready ...`、
  `IWL: MAC clock ready ...`、`IWL: M2b OK: ownership + APM init complete (no firmware)`；
- `CSR_HW_REV` 仍为 `0x00000332`；
- 不挂死、不触发 #PF/机器重启；
- 失败路径能回滚并继续启动其他部分。

风险：

- 9560 的 integrated 电源/晶振时序与普通 PCIe 不同；
- reset 可能影响 PCIe 链路；必须先做超时和错误码；
- 不能照搬 e1000/普通 PCIe 初始化；
- 目标机 RSDT 没有 MADT/MCFG，M2c 之后仍用 CF8/CFC，不依赖 ECAM。

### M2c：FH 固件下载

状态：代码已实现；QEMU 无设备路径通过；目标机首次运行在 section 0 的
FH DMA 超时，根因是 `0x00404000` 落在 extended-address 窗口而缺少
`LMPM_CHICK` bit0；已修复并复测中。

工作：

- 用 M1c DMA 分配连续 chunk（大小取上游 `FH_MEM_TB_MAX_LENGTH`，
  并准备 4 KiB 回退）；
- 对每个 section 分块：
  - 复制到 DMA buffer；
  - 写 `FH_TCSR_CHNL_TX_CONFIG_REG(FH_SRVC_CHNL)`；
  - 写 `FH_SRVC_CHNL_SRAM_ADDR_REG`、`FH_TFDIB_CTRL0/1`、
    `FH_TCSR_CHNL_TX_BUF_STS_REG`；
  - 使能 FH DMA，等待完成中断或带超时的轮询；
- 处理 extended address 区间（`LMPM_CHICK`）；
- 每个 CPU section 完成后更新 `FH_UCODE_LOAD_STATUS`；
- 9000 走 `iwl_pcie_load_given_ucode_8000`（`device_family >= 8000`，`mac_cfg->gen2` 仍为 false；不是非-gen2 `iwl_pcie_load_given_ucode`）；
- M2c 只加载 INIT；REGULAR 必须等 INIT 运行并收到 ALIVE 后，在 M2d/M2e 再加载；
- INIT 的 9 个 section 无 separator，全部作为 CPU1 加载；随后 CPU2 空转并写
  `FH_UCODE_LOAD_STATUS=0xFFFFFFFF`；
- `dst` 在 `0x00040000..0x00057FFF` 时，加载前置 PRPH `LMPM_CHICK` bit0，
  完成后清除；
- 使能 `CSR_INT_MASK` 的 `FH_TX` 位，轮询 `CSR_INT` 的 FH_TX 完成位；
  当前没有 FH 中断 handler，所以不依赖中断上下文；
- 不在中断上下文做长等待。

验收：

- 所有 INIT section 无超时完成；
- load status 位正确；
- 固件开始运行（随后进入 M2d 等 ALIVE）；
- 失败时打印具体 section/chunk/CSR；
- 目标机首次运行已确认失败日志能定位到 section/chunk。

风险：

- FH 寄存器/队列语义必须逐项对照上游；
- chunk 大小、地址扩展、DMA 可见性屏障容易出错；
- 固件 image 的 section 顺序/分隔符必须按 `iwl_pcie_load_cpu_sections_8000`；`0xFFFFCCCC` / `0xAAAABBBB` 必须中断当前加载段；
- 不能把“寄存器写成功”当成“固件加载成功”。

### M2d：RX/ICT 与 ALIVE

工作：

- 初始化 FH RX 队列、RSCSR/RFH、ICT table；
- 用 M1b 的 MSI-X 分配默认 vector（当前 vector `0x50`），
  使能 FH/HW 中断；
- 等待 `ALIVE` 通知（`CSR_MSIX_HW_INT_CAUSES_REG_ALIVE` 路径）；
- 解析 ALIVE response：版本、API、RF/步进信息；
- 状态机进入 `FW_ALIVE`；
- 失败超时后停止 DMA/中断，报告最后状态。

验收：

- 目标机日志出现 ALIVE（版本/API 合理）；
- 无中断风暴、无未处理异常；
- 固件崩溃/超时有明确诊断。

风险：

- ICT/RX 队列布局和 MSI-X table entry 必须与 16 vectors 一致；
- ALIVE 可能依赖 RX 队列先就绪；
- 中断处理必须短，通知入队，不能在 ISR 里等命令。

### M2e：命令/通知最小闭环

工作：

- 建立 TX command queue（TFD）；
- 实现 `reserve/submit/wait_reply/release`；
- 序号匹配、超时、错误码；
- 先做一条无副作用命令（例如 echo / alive 后最小配置），
  不做 MAC/PHY 大配置；
- 命令 response 与异步 notification 分流。

验收：

- 命令发出后收到匹配 response；
- 超时/错误可恢复；
- 不破坏 ALIVE 状态。

风险：

- 命令头/队列布局、TFD 数量、byte count table 必须按上游；
- 异步通知与命令 response 可能共用 RX 路径；
- 不同命令的 response 语义不同（同步/异步/无回复）。

### M2 完成定义

- 目标机：固件 `FW_ALIVE`，至少一条命令成功；
- 所有失败路径有日志/超时，不挂死；
- QEMU 回归仍通过（无 9560 时跳过设备路径）；
- M2 代码全部使用功能名，不出现里程碑文件名。

---

## 4. M3：Wi-Fi 管理面与数据面

M3 从“固件活着”到“能连接 AP”。

### M3a：扫描

- 构造 scan 配置/信道列表；
- 发送 scan 命令，接收 scan 完成/结果通知；
- 输出 SSID/BSSID/频段/信号；
- 超时、abort、重复 scan。

验收：目标机列出周围 AP；无内存泄漏/队列卡死。

### M3b：开放网络认证/关联

- 按 iwlmvm 路径建立 MAC context / station；
- 构造并发送 auth/assoc 管理帧（TXD_CMD 路径）；
- 处理 auth/assoc response、状态码、超时；
- 关联后配置基本 rate/HT/VHT（先最小集）。

验收：连接开放 AP，固件报告关联成功。

### M3c：WPA2-Personal（可选，视范围）

- 4-way handshake / EAPOL；
- 安装 pairwise/group key（`ADD_STA_KEY` 等）；
- CCMP 加解密由固件执行时的密钥/队列配置；
- 失败/重连/去认证。

验收：WPA2 AP 连接并完成加密 ping；不记录明文凭据。

### M3d：802.11 数据面与 netdev

- RX_MPDU/802.11 帧 → LLC/SNAP → Ethernet-like；
- TX Ethernet → 802.11 数据帧；
- `netdev` 接口：MAC、MTU、link state、TX/RX；
- 先把 e1000 也收敛到 netdev，避免 IP 层绑定 e1000。

验收：netdev 能收发帧；ARP/ICMP 可用。

---

## 5. M4：IP 栈与 DHCP

- 静态 IP → DHCP 客户端；
- ARP/IPv4/ICMP/TCP 接到 netdev；
- MTU/分片策略、校验和、超时；
- DNS（可选）；
- 目标机通过 Wi-Fi ping 网关、TCP 连接。

验收：DHCP 获取地址，ping 网关，TCP 握手/收发；断线重连。

---

## 6. M5：稳定性与恢复

- 固件崩溃/复位恢复；
- 队列满、丢中断、命令超时；
- 反复连接/断开、冷启动；
- 内存/队列泄漏检查；
- 性能/功耗后续评估。

验收：长时间运行无死锁/越界；失败可恢复或安全停机。

---

## 7. 测试矩阵

| 环境 | 能验证 | 不能宣称 |
|---|---|---|
| QEMU OVMF（无 9560） | M2a section 解析、M1 平台回归、无设备时启动 | 9560 reset/FH/ALIVE/RF |
| 目标机（Lenovo 81YJ） | 真实 BAR/CSR、MSI-X、固件下载、ALIVE、Wi-Fi | 其他平台/BIOS 组合 |
| 主机侧单测 | TLV/section 解析、边界/错误码、状态机 | 硬件时序/中断 |
| 失败注入 | 缺固件、坏 magic、截断 TLV、超时、队列满 | 空中行为 |

每次目标机测试都读 `MiniOSLog`，不依赖拍照。日志超过 8 KiB 时提高
`KLOG_BUF_SIZE`/变量上限，或按阶段拆分变量。

---

## 8. 关键风险与决策

1. **9000 加载路径**：`mac_cfg->gen2` 为 false，但 `device_family >= 8000`，
   所以 `iwl_trans_pcie_start_fw` 走 `iwl_pcie_load_given_ucode_8000`，
   不是非-gen2 `iwl_pcie_load_given_ucode`；M2c 按此实现。
2. **FH chunk/扩展地址**：`FH_MEM_TB_MAX_LENGTH`、`LMPM_CHICK` 和
   9000 section 地址范围必须逐项核对。
3. **MSI-X 向量**：先 1 个默认 vector；RX 多队列时再分配更多，
   保持 table/PBA 在 BAR0 `0x2000/0x3000`。
4. **reset 风险**：M2b 先做可超时、可回滚的 reset，不直接进入
   FH 下载。
5. **命令/通知**：命令 response 与异步 notification 必须分流；
   ISR 只入队。
6. **WPA2 范围**：先开放网络；WPA2 作为 M3c 单独决策。
7. **许可**：参考/移植上游 iwlwifi 时保留
   GPL-2.0 OR BSD-3-Clause 版权/许可声明；不提交固件二进制。
8. **日志变量**：`MiniOSLog` 取代 `MiniOSM0Log`；旧变量由内核在新变量
   写入成功后删除。

---

## 9. 提交与验收规范

- 每个 M2 子步骤独立提交，提交信息用功能名（例如
  `iwl: parse firmware sections`、`iwl: reset and acquire device`）；
- 提交前必须：`uefi/build.sh` 无 warning、QEMU 回归、目标机日志；
- 不提交 `*.jpg`、`uefi/build/`、固件二进制；
- 文档/设计变更与代码同批提交；
- 失败/超时日志要能定位到 section/chunk/CSR/命令序号。

---

## 10. 下一步

1. M2a 已完成：QEMU + 目标机日志均验证 section 布局（目标机 7510 字节）；
2. M2b 已完成：QEMU + 目标机真机验证（目标机 `MiniOSLog` 8513 字节）；
3. M2c 代码已完成并在目标机复测 `LMPM_CHICK` 修复；通过后更新日志/文档并提交；
4. M2d：RX/ICT + ALIVE；
5. M2e：命令/通知最小闭环。
