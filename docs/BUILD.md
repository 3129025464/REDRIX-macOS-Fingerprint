# 构建与制作

本仓库独立构建 `RedrixFingerprint.kext`。版本为 **0.1.2**，目标为 Intel x86_64 macOS。输出是开发用内核扩展，构建脚本不会安装驱动或修改 EFI。

## 1. 先运行主机测试

Linux / WSL 准备 Python 3.9+ 和 C 编译器：

```sh
python3 scripts/test_host.py
python3 scripts/test_host.py --out build/host-tests
```

默认使用临时目录并在结束后清理；`--out` 会保留单次测试目录、可执行文件和 `results.json`。测试使用模拟回调，不依赖 macOS、传感器、SDK 或声卡仓库。

## 2. 准备本地依赖

| 依赖 | 用途 |
|---|---|
| Python 3.9+ | 构建和验证入口 |
| Clang / LLVM 19 | `clang-19`、`clang++-19`、`llvm-nm-19` |
| [MacKernelSDK](https://github.com/acidanthera/MacKernelSDK) | `Headers/IOKit` 和 `Library/universal/libkmod.a` |
| 支持 `-kext` 的 Apple ld64 / [cctools-port](https://github.com/tpoechtrager/cctools-port) | 链接 x86_64 Mach-O kext |

自行准备依赖并遵守其许可。本仓库不附带 Apple KDK 提供者二进制，也不下载工具链。已复验的 Linux 工具版本见 [验证记录](VALIDATION.md)。

## 3. 构建

将示例绝对路径替换成自己的目录：

```sh
python3 scripts/build.py \
  --sdk /path/to/MacKernelSDK \
  --ld /path/to/x86_64-apple-darwin20-ld \
  --out /path/to/fingerprint-build
```

入口会先检查依赖，然后调用 `Source/build.py`。编译三个文件：`RedrixFingerprint.cpp`、`rx_fp_protocol.c`、`kmod-info.c`。结果位于：

```text
fingerprint-build/
└── RedrixFingerprint.kext/
    └── Contents/
        ├── Info.plist
        └── MacOS/RedrixFingerprint
```

底层脚本检查 Mach-O 架构、bundle identifier、`kmod_info` 和协议链接符号。编译成功只说明生成了目标文件，不能替代 macOS 加载和硬件应答检查。

## 4. 接入自己的测试 EFI

先备份并准备自己的 OpenCore 测试目录。使用 `python3 Tools/enable_fingerprint.py --help` 查看参数，向该工具显式传入新构建的 bundle 和自己的 EFI 目录。它会修改这份测试目录，因此不要指向日用 EFI 或唯一副本。之后用与自己 OpenCore 版本对应的 `ocvalidate` 检查配置。

仓库不提供整机 EFI、设备序列号或安装镜像。成功进入 macOS 后，运行 `sh Tools/collect-fingerprint.sh`，或者：

```sh
ioreg -r -c RedrixFingerprint -l -w 0
```

只有实际的 `ProbeStatus=identified` 才说明 HELLO 和 FP_INFO 本次通过。报告前删除诊断文件中的设备标识。完整判读见 [适配教程](PORTING.md)。
