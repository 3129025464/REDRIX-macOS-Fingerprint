<p align="center">
  <img src="docs/assets/hero.svg" width="100%" alt="REDRIX macOS Fingerprint — 指纹 MCU 只读探测、源码与适配" />
</p>

<p align="center">
  <strong>从 GSPI 传输到协议解析，建立可以验证的指纹驱动基础。</strong><br />
  HP Elite Dragonfly Chromebook · REDRIX · Intel x86_64
</p>

<p align="center">
  <strong>简体中文</strong> · <a href="README.en.md">English</a><br />
  <a href="docs/BUILD.md">制作驱动</a> ·
  <a href="docs/PORTING.md">适配方法</a> ·
  <a href="docs/ARCHITECTURE.md">驱动架构</a> ·
  <a href="docs/VALIDATION.md">验证记录</a> ·
  <a href="LICENSES.md">许可与来源</a>
</p>

<p align="center">
  <a href="https://github.com/3129025464/REDRIX-macOS-Fingerprint/actions/workflows/host-tests.yml"><img src="https://github.com/3129025464/REDRIX-macOS-Fingerprint/actions/workflows/host-tests.yml/badge.svg" alt="Host tests" /></a>
</p>

---

**REDRIX macOS Fingerprint** 公开 REDRIX 指纹 MCU 的传输、协议解析和 macOS 探测驱动源码，配套构建脚本、主机测试与适配说明。当前源码基线为 **RedrixFingerprint 0.1.2**，重点是可靠地识别设备和读取其声明的能力。

> [!IMPORTANT]
> **这是只读探测驱动。** 尚未实现指纹录入、模板匹配、Touch ID 或解锁。39 个主机协议场景已通过；REDRIX 真机进入 macOS、驱动加载及传感器应答仍待验证。

## 当前能力

| 层级 | 实现内容 | 状态 |
| :--- | :--- | :--- |
| **传输** | REDRIX GSPI 与 ChromiumOS EC Host Protocol v3 | 源码已提供；真实传输待验 |
| **身份探测** | 命令版本协商、传感器信息与格式描述解析 | 32 个主机身份场景通过 |
| **能力探测** | 查询命令版本，读取已声明的只读能力 | 7 个主机能力场景通过 |
| **macOS 集成** | kext 与 IORegistry 状态报告 | 公开源码完整重建通过；实机加载待验 |
| **生物识别功能** | 录入、匹配、Touch ID、解锁 | **未实现** |

```mermaid
flowchart LR
    A[RedrixFingerprint kext] --> B[GSPI 传输]
    B --> C[EC Host Protocol v3]
    C --> D[命令版本协商]
    D --> E[身份 / 格式描述]
    D --> F[只读能力]
    E --> G[IORegistry 探测状态]
    F --> G
    classDef transport fill:#172e43,stroke:#59b9d2,color:#e9f8ff;
    classDef protocol fill:#2a2442,stroke:#a28ade,color:#f2edff;
    class A,B,C transport;
    class D,E,F,G protocol;
```

## 快速开始

在 **Linux x86_64 或 WSL Debian** 中准备 Python 3 与 C 编译器，从仓库根目录运行：

```sh
python3 scripts/test_host.py
```

测试使用模拟响应验证协议行为，无需 macOS 内核 SDK，不访问真实传感器，也不进行指纹采集。

查看 kext 构建入口：

```sh
python3 scripts/build.py --help
```

工具链、SDK 和链接器的准备方式见 [制作驱动](docs/BUILD.md)。

## 阅读源码

| 入口 | 适合做什么 |
| :--- | :--- |
| [`Source`](Source) | 阅读 GSPI 传输、协议解析、macOS 内核扩展与构建实现 |
| [`Source/PROTOCOL.md`](Source/PROTOCOL.md) | 理解协议来源、命令版本与响应布局 |
| [`Source/tests`](Source/tests) | 查看主机协议场景和失败路径 |
| [`References`](References) | 核对板级信息与上游协议参考 |
| [`scripts`](scripts) · [`Tools`](Tools) | 运行构建/测试入口与辅助工具 |

## 如何适配

| 阶段 | 核对内容 | 验收依据 |
| :--- | :--- | :--- |
| **01 · 确认设备** | ACPI 路径、父节点、MCU 与传感器组合 | 可追溯的硬件信息 |
| **02 · 确认传输** | GSPI 控制器、片选、时钟、模式与时序 | 真实设备的传输应答 |
| **03 · 确认协议** | 命令版本、长度、状态码和格式描述 | 协议场景与错误路径测试 |
| **04 · 制作 kext** | SDK、链接器、声明依赖与设备匹配 | 构建日志与接口核对 |
| **05 · 实机探测** | macOS 加载、IORegistry 状态与 MCU 返回 | 真实的探测结果 |

详细方法见 [适配说明](docs/PORTING.md)。`ProbeStatus=identified` 需要在目标机器上实际观察；即使出现该状态，也仅说明对应探测成功，不能推导出录入、匹配或解锁可用。

## 验证进度

**2026-12-23** 对公开源码和导入基线完成的本机离线检查：

| 检查 | 结果 |
| :--- | :--- |
| 身份协议 | **32** 个场景通过 |
| 只读能力协议 | **7** 个场景通过 |
| 公开源码完整重建 | 新 `scripts/build.py` 入口构建成功；Mach-O 与 Info.plist 均与原成品逐字节相同 |
| 公开测试入口 | 新 `scripts/test_host.py` 入口再次通过全部 **39** 个协议场景 |
| 原 kext 的声明依赖 | **315/315** 导入符号匹配对应提供者 |

协议测试覆盖正常响应、版本协商、超时、长度、重复项、截断及其他错误路径。公开源码已经完整重建，接口检查也已通过；macOS 实机加载和传感器应答仍需分别验收。详见 [验证记录](docs/VALIDATION.md)。

## 发布范围与许可

仓库提供指纹源码、制作方法、适配说明与脚本。Apple KDK 提供者二进制、完整 EFI、ROM、机器标识和个人设备日志不在分发范围内。

源码保留原有版权头、来源与许可，按各文件及 [许可与来源](LICENSES.md) 使用。需要 KDK 做接口核对时，请自行准备匹配版本。

## 参与开发

欢迎提交传输、协议解析、构建和设备匹配方面的补丁或实测记录。Issue / Pull Request 请包含：

1. 机型、ACPI/控制器信息、系统和工具链版本。
2. 测试提交、最小复现步骤和预期行为。
3. 已通过的主机测试或实机检查，以及尚未验证的部分。
4. 移除序列号、UUID、个人路径及生物识别数据后的日志。

下一步以真实传输应答、macOS 加载与 IORegistry 探测状态为验收目标。新增录入、模板匹配或系统登录集成需要独立实现和验证。

声卡驱动独立维护于 **[REDRIX macOS Audio](https://github.com/3129025464/REDRIX-macOS-Audio)**。

---

<p align="center">
  <sub>REDRIX macOS Fingerprint · Read-only probing, source &amp; porting notes.</sub><br />
  <sub>协议来源与上游贡献见 <a href="Source/PROTOCOL.md">PROTOCOL.md</a> 和 <a href="LICENSES.md">LICENSES.md</a>。</sub>
</p>
