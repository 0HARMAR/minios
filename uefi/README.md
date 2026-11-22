# Mini-OS UEFI 启动 + Intel Wi-Fi 平台 bring-up（`wifi-bringup` 分支）

这个分支在 Mini-OS 上增加一条原生 UEFI 启动链，并在真实笔记本上
把 Intel Wi-Fi 设备从 PCIe/APM 一路带到 **Qu gen2 固件 ALIVE**。

当前已经验证：

- UEFI 加载 `BOOTX64.EFI`，从 ESP 读取 `KERNEL.BIN`；
- 建立恒等映射页表，退出 Boot Services，进入 64 位内核；
- 枚举 PCI、映射 BAR0、初始化 Local APIC/IDT/MSI-X；
- 建立页分配器和 DMA 分配器；
- 对 Wi-Fi 设备做 PCI ownership、APM 初始化和 NIC access；
- 解析 Qu C0/JF 固件；
- 通过 context-info 把固件放进 DRAM、启动 CPU；
- 从 RFH queue 0 收到 `REPLY_ALIVE`，状态 `0xcafe`。

**尚未实现**：固件 host command（命令队列已分配）、扫描、认证、802.11 数据面、IP/DHCP。

---

## 1. 目标设备：9560 RF + Qu C0 MAC

目标机是 Lenovo 81YJ / XiaoXinAir-14IIL 2020，i5-1035G1，16 GB，
Windows 11。Wi-Fi 在 Windows 中显示为：

```text
Intel(R) Wireless-AC 9560
PCI\VEN_8086&DEV_34F0&SUBSYS_02348086&REV_30
```

但 Linux 对 `8086:34F0` 的 MAC 配置是 **Qu C0 / 22000 gen2**，不是
9000 PCIe 9560：

- `CSR_HW_REV=0x00000332`，即 `CSR_HW_REV_TYPE_QU_C0`；
- Linux `iwl_qu_medium_latency_mac_cfg`：`gen2=true`、family 22000；
- RF 配置由 `IWL_DEV_INFO(iwl_rf_jf, ...)` 覆盖为 JF2/9560；
- 固件前缀是 `iwlwifi-Qu-c0-jf-b0`，API 77。

所以本项目**不使用** 9000 的 FH service-channel 固件下载；Qu gen2 走
context-info + DRAM 路径。仓库里仍保留 9000 实验代码，但当前
`kernel.c` 只调用 `iwl_gen2_probe()`。

目标机 U 盘上的固件文件名仍叫 `WIFI9.UC`，内容实际是：

```text
iwlwifi-Qu-c0-jf-b0-77.ucode
1323308 bytes
```

---

## 2. 目录结构

```text
uefi/
├── boot/                 # BOOTX64.EFI、UEFI 定义、handoff
├── common/               # printf/memcpy/串口
├── include/bootinfo.h    # loader -> kernel 的 BootInfo
├── kernel/
│   ├── kernel.c          # 入口和探测顺序
│   ├── arch/             # APIC、IDT、PIT delay
│   ├── bus/pci.c         # bus 0 枚举、BAR、capability
│   ├── drivers/iwl/
│   │   ├── iwl_csr.h     # CSR/PRPH/中断位
│   │   ├── iwl_trans.c/h # BAR0、PCI command、CSR 读写
│   │   ├── iwl_apm.c/h   # ownership、APM、NIC access
│   │   ├── iwl_gen2.c/h  # Qu gen2 context-info 启动
│   │   ├── iwl_ctxt.h    # context-info ABI
│   │   ├── iwl_rx.c/h    # RFH RX 表、ALIVE 轮询
│   │   └── iwl_fw_load.c # 旧 9000 FH 路径（不再调用）
│   ├── fw/               # iwlwifi TLV 解析
│   ├── lib/              # 日志和 UEFI NVRAM 变量
│   ├── mm/               # 内存映射、页、DMA
│   ├── acpi/             # RSDT/MADT/MCFG
│   └── selftest/         # 平台自检
├── tools/                # mkdisk.py、genfont.py
├── build.sh
├── mkdisk.sh
├── run_qemu.sh
└── README.md
```

构建产物：

```text
uefi/build/BOOTX64.EFI
uefi/build/KERNEL.BIN
uefi/build/WIFI9.UC       # 构建时选中的固件
uefi/build/minios-uefi.img
```

---

## 3. 构建 / 制盘 / QEMU

依赖：`gcc`、`binutils`、`python3`；QEMU 另需 `qemu-system-x86_64`、
`ovmf`，截图可选 `ffmpeg`。

```bash
./uefi/build.sh
./uefi/mkdisk.sh
./uefi/run_qemu.sh
```

QEMU 没有 `8086:34F0`，所以只会验证平台回归和“无设备跳过”：

```text
IWL: 34F0/Qu not present; gen2 boot skipped
```

**QEMU 不能验证** APM、context-info、RFH、ALIVE；这些必须在目标机验证。

---

## 4. 目标机启动与日志

1. 构建 kernel 和磁盘镜像；
2. 把 `KERNEL.BIN` 和 Qu 固件写到 U 盘 `EFI/MINIOS/`；
3. Secure Boot 关闭，U 盘启动；
4. 内核在最后打印 `SYSTEM HALTED`，不自动 warm reset；
5. 长按电源/拔电冷启动回 Windows，再读 NVRAM 日志。

当前目标机 U 盘：

```text
KERNEL.BIN  233244 bytes
SHA256      4D67B458986BED69F89408427099DF99D8B99D0B5D0B865F078DDE7B29BEB032

WIFI9.UC    1323308 bytes
SHA256      5BFA97C596D5411F58D749F588081FC385107E838C70597428F05C4FDDACF236
```

### 4.1 成功日志

```text
--- iwlwifi gen2 context-info boot ---
IWL: gen2 context-info boot (Qu C0 / JF)
IWL: gen2 HW_REV=0x00000332 GP_CNTRL=0x08040005
IWL: gen2 PCI command=0x0006 (bus master enabled)
IWL: MSI-X disabled for polled Rx (cap=0x80 ctl=0x400f)
IWL: gen2 RX tables ready=56 bd=... used=... stts=... (RFH left to firmware)
IWL: gen2 firmware sections=48 (TLV 19)
IWL: gen2 DRAM map lmac=12 umac=14 paging=20 pieces=46
IWL: gen2 context=... control=0x00000960 size=1792
IWL: gen2 CPU kicked; waiting for ALIVE
IWL: ALIVE/RX interrupt cause=0x00000001
IWL: RFH restock wptr=56
IWL: Rx packet len=148 cmd=0x01 group=0 seq=0xc000
IWL: ALIVE status=0xcafe lmac=77.1856988491 type=1 subtype=0
IWL: ALIVE received after 1 ms
IWL: gen2 ALIVE complete
```

真实目标日志保存在 `uefi/build/gen2-alive-target.log`，共 10376 字节。

### 4.2 NVRAM 日志

内核退出前用 UEFI Runtime Services 写：

```text
变量名: MiniOSLog
GUID:   {4d304f53-0001-4d30-9a4b-4d304c4f4731}
```

Windows 下用管理员 PowerShell + `SeSystemEnvironmentPrivilege` 调
`GetFirmwareEnvironmentVariableW` 读取。日志是 NUL 结尾的文本，不要把
前 4 字节当长度；按第一个 `\0` 截断。

---

## 5. gen2 启动流程

```text
PCI: 打开 34F0 的 BAR0、memory + bus master
APM: PCI_OWN_SET/OS_ALIVE、INIT_DONE、MAC_CLOCK_READY、NIC access
RX:  分配 RFH RBD/used/status 表，预置 56 个 RBD，不写 RFH 寄存器
固件: 解析 TLV 19，按 separator 分 LMAC/UMAC/paging
DRAM: 每段 dma_alloc + 复制，填 context_info.dram.*
CTXT: 填 version/control/rbd_cfg/hcmd_cfg，写 CSR_CTXT_INFO_BA
KICK: 写 UREG_CPU_INIT_RUN=1
ALIVE: 固件配置 RFH；ALIVE 中断后写 RFH WPTR=56；轮询 status 收包
```

关键点：**gen2 不在 kick 前配置 RFH**。Linux 的
`iwl_pcie_gen2_rx_init()` 只分配 RX 表，注释明确：

```text
We don't configure the RFH.
Restock will be done at alive, after firmware configured the RFH.
```

ALIVE 中断到来后，主机要推进 `RFH_Q0_FRBDCB_WIDX_TRG`（MMIO `0x1c80`），
否则固件配置完 RFH 也不会把 ALIVE 包写进 ring。

---

## 6. 安全注意

- 没有写 Wi-Fi flash/NVRAM；写的是设备 SRAM、PCI 配置和 CSR。
- 内核不再自动 warm reset；测试失败时停在 `SYSTEM HALTED`。
- 之前在半初始化状态下 warm reset 回 Windows 会让 9560 从设备管理器消失；
  冷启动（关机、拔电、长按电源）可恢复。
- 当前测试后如果 Wi-Fi 异常，先冷启动，不要普通重启。

---

## 7. 下一步

1. 发送第一条 host command，验证 TFD 队列和固件响应；
2. 发送 `REPLY_ALIVE`，确认固件命令通路；
3. 读取固件能力/配置，发 scan 命令；
4. 再进入认证、802.11 数据面和 IP。


## A-phase port

`drivers/iwl/port/` is the Linux-derived Qu C0/JF gen2 transport.
`kernel.c` calls `iwl_port_probe()`; the old 9000/gen2 experiment files
remain for reference only.  A-phase build: 251452 bytes, SHA256
`515247f8b4e4e4160f9dc59d0d5730e82d33d21f7e2999c85ad53acb0be2c0a7`.
