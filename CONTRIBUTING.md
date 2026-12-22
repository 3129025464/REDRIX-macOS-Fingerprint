# 参与开发 / Contributing

欢迎提交可复现的修复、主板适配与文档改进。

1. 说明主板、固件和目标 macOS 版本，并记录修改前后的行为。
2. 将硬件匹配、传输协议、功能实现与文档修改分开提交。
3. 运行 `python3 scripts/test_host.py`，附上实际结果；修改内核侧代码时额外记录所用工具链和构建结果。
4. 区分离线回放、成功构建、系统加载和实机功能。未验证项明确标注。
5. 保留现有版权和 SPDX 标记；贡献内容遵循对应文件的许可，参见 [LICENSES.md](LICENSES.md)。

提交 issue 或日志前，移除 SMBIOS 序列号、UUID、MAC 地址、用户名、令牌和个人数据。请勿提交整机 EFI、KDK 二进制、指纹图像/模板或未获分发授权的外部数据。

For a useful contribution, include the board and firmware, the observed failure, the smallest focused change, host-test results, and the exact scope of hardware validation. Preserve upstream notices and remove device-specific identifiers before sharing evidence.
