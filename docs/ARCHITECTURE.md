# 架构与源码导航

```mermaid
flowchart TD
    P[PCI personality · Info.plist] --> A[IOKit / ACPI matching]
    A --> H[GSPI1 power + MMIO + bounded PIO]
    H <--> W[EC host protocol v3]
    W --> I[HELLO / FP_INFO negotiation]
    I --> C[Read-only capability queries]
    C --> R[IORegistry diagnostics]
    H --> X[Controller state restoration]
    T[Host test callbacks] --> W
```

| 文件 | 职责 |
|---|---|
| `Source/Info.plist` | PCI 匹配、bundle 版本和依赖 |
| `Source/RedrixFingerprint.cpp` | IOKit 驱动、ACPI 资源、电源、GSPI PIO、恢复与 IORegistry 属性 |
| `Source/rx_fp_protocol.c` | 纯 C 的帧协议、版本协商、只读能力查询、ACPI 资源解析 |
| `Source/rx_fp_protocol.h` | 回调、结果及错误接口 |
| `Source/tests/protocol.c` | 可在普通 Linux 主机运行的协议与资源回放 |
| `Source/kmod-info.c` | kext 入口元数据 |
| `Source/PROTOCOL.md` | 上游协议版本与布局来源 |
| `scripts/build.py` | 参数化依赖检查与构建入口 |
| `scripts/test_host.py` | 独立主机测试入口 |
| `Tools/` | 开发用 EFI 接入与 macOS 诊断采集 |

声卡工程独立维护在 [REDRIX-macOS-Audio](https://github.com/3129025464/REDRIX-macOS-Audio)。本探测器不依赖声卡仓库进行编译或协议测试。
