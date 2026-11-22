# Intel Wireless-AC 9560 设备信息

## 目标机

```text
Machine:  Lenovo 81YJ / XiaoXinAir-14IIL 2020
CPU:      Intel Core i5-1035G1 (Ice Lake)
BIOS:     DSCN22WW(V1.08), UEFI, Secure Boot off
OS:       Windows 11
```

## PCI

```text
BDF:        00:14.3
Vendor:     8086
Device:     34F0
Subsystem:  8086:0234
Revision:   30
Class:      0280 (network controller)
ACPI:       \_SB.PCI0.CNVW
Windows:    Intel(R) Wireless-AC 9560
```

## Linux 映射

```text
MAC:        Qu C0, family 22000, gen2 = true
mac_cfg:    iwl_qu_medium_latency_mac_cfg
RF:         JF2 / 9560
rf_cfg:     iwl_rf_jf
firmware:   iwlwifi-Qu-c0-jf-b0-77.ucode
FW API:     77
```

启动路径：

```text
iwl_trans_pcie_gen2_start_fw()
  -> iwl_pcie_gen2_nic_init()
  -> iwl_pcie_ctxt_info_init()
  -> UREG_CPU_INIT_RUN
  -> RFH / REPLY_ALIVE
```

不是 9000 PCIe 9560，不使用 FH service channel 9 下载。

## 目标机读出的寄存器/资源

```text
BAR0:              0x6013124000, 64-bit non-prefetchable, 16384 bytes
PCI command:       0x0006 (memory + bus master)
MSI:               64-bit capable, disabled
MSI-X:             16 vectors, table BIR0 offset 0x2000, PBA offset 0x3000
CSR_HW_REV:        0x00000332  (QU_C0)
CSR_GP_CNTRL:      0x08040005  (MAC clock ready, init done)
CSR_HW_IF_CONFIG:  0x0048fc02  (radio type/step/dash written)
CSR_HW_RF_ID:      0x00105110  (JF)
Firmware size:     1323308 bytes
```
