# 从 REDRIX 适配到另一块主板

这是一个 **ChromiumOS 指纹 MCU 的只读识别与能力探测器**。硬件接口层与协议解析层分离，方便逐层核对。当前实现没有图像采集、模板录入、匹配、Touch ID 或解锁功能。

## 1. 固定主板证据

记录实际主板名、CPU/PCH、固件版本、PCI 枚举、ACPI 的 SPI 控制器及其子设备资源。对照对应机型的 coreboot devicetree、ChromeOS EC 命令定义和传感器接线。参考文件位于 `References/`，并不自动证明另一台 Chromebook 使用相同硬件。

当前 REDRIX 的匹配条件可以直接在源码核对：

| 证据 | 当前输入 | 所在文件 |
|---|---|---|
| PCI vendor/device | `8086:51ab` | `Source/Info.plist`、`RedrixFingerprint.cpp` |
| PCI 位置 / ACPI ADR | `00:1e.3` / `0x001e0003` | `RedrixFingerprint.cpp` |
| 控制器 / 子设备 | `SPI1` / `CRFP` | `RedrixFingerprint.cpp` |
| compatible | `google,cros-ec-spi` | `RedrixFingerprint.cpp` |
| SPI 目标频率 | 1 MHz | `RedrixFingerprint.cpp` |
| 资源检查 | 父控制器、CS0、模式、时钟、重复/截断资源 | `rx_fp_protocol.c`、`tests/protocol.c` |

不能仅替换 PCI ID 就认为完成适配。匹配、ACPI 资源、时钟、片选、电源和寄存器布局必须同时成立。

## 2. 分离控制器与协议修改

`RedrixFingerprint.cpp` 负责 IOKit 匹配、ACPI 电源、MMIO、PIO 传输、有限时等待以及资源恢复。移植时先核对平台寄存器文档、映射大小、时钟与复位语义，保持所有等待有期限；失败路径仍应恢复已更改的控制器状态。

`rx_fp_protocol.c/.h` 只依赖传输回调，处理 EC host protocol v3、响应长度与校验、HELLO、FP_INFO 版本协商和能力字段。不同主板若仍使用兼容 EC 协议，应先复用这一层，并用真实协议定义补充回放用例。

## 3. 扩充主机回放

在 `Source/tests/protocol.c` 增加新资源描述与协议版本样本，然后执行：

```sh
python3 scripts/test_host.py
```

至少覆盖错误父控制器、错误模式/片选/时钟、截断与重复资源、超时、错误长度、未知命令、版本协商失败和清理失败。既有 39 个场景应继续通过。不要以放宽所有校验来获得一次成功响应。

## 4. 制作测试件与实机判读

按 [构建说明](BUILD.md) 生成 kext，先使用独立测试 EFI。保持原机配置和恢复入口，记录本次源码提交、构建命令和诊断输出。

| 状态 / 字段 | 说明 |
|---|---|
| 无驱动节点 | 先看加载状态、PCI personality 和 ACPI 父子关系 |
| `power-unavailable` | 电源阶段未能按期完成 |
| `controller-error` | 控制器设置或传输阶段失败 |
| `identification-failed` | 身份协议未完成 |
| `restore-failed` | 状态恢复失败，不能算探测成功 |
| `identified` | HELLO 与 FP_INFO 已通过；仍不代表录入或认证可用 |
| `FPInfoVersionMask` / `FPInfoVersion` | MCU 声明的版本与实际选用版本 |
| `CapabilityError` / `CapabilityECResult` / `CapabilityIOError` | 可选能力查询失败原因 |

`ObservedFPMode` 来自 `DONT_CHANGE` 只读查询；模式值和事件版本位图不能证明有手指按下。当前探测结束后释放 SPI 资源，不采集图像、不读写模板。

## 5. 提交适配结果

将主板参数修改、平台传输修改和协议修改分开提交。提供主板来源、修改理由、离线测试输出和已脱敏的实机证据；未实测项写清楚。新增完整指纹功能需要另行设计采集、模板生命周期与系统接口，不能靠修改项目名称或状态标记完成。
