# Firmware protocol references

The x86_64 probe uses the ChromiumOS EC host protocol v3 over SPI. The sensor's `FP_INFO` command version is negotiated separately. Google EC commit `54ae0c003f903bb319d9341dae25385d4abf99df`, `include/ec_commands.h` SHA-256 `8e8aa37d535767b492292a5f6c43cbbde1d0a0225999c3b6b0e705f0ebcbb2b7`, defines the command tables and layouts used here. The local Windows reference is the General-Standard 2.0.23.49 driver, in particular `crosfingerprint/fp_info.h` and `crosfingerprint/fp_session.h`.

`FP_INFO` v0 and v1 use 32 and 48 bytes respectively. v2/v3 begin with 36 bytes of sensor and template metadata. Their per-format descriptors occupy 16 and 20 bytes respectively. Firmware can return a compact list or a ten-entry allocation with only the first `num_capture_types` entries active. Decode the vendor-native entry by capture type and validate the active descriptors before publishing their metadata. An advertised but rejected version is reported as a protocol error. The optional v1/v0 probe is for firmware explicitly rejecting the version-discovery command itself.

The two optional GET_CMD_VERSIONS queries target FP_MODE and GET_NEXT_EVENT. When the MCU declares mode command v0, the probe sends only the DONT_CHANGE read. Observing these replies identifies available ABI versions. A live finger edge additionally requires an armed operation and a matching event from the board.

[ChromiumOS EC command declarations](https://chromium.googlesource.com/chromiumos/platform/ec/+/54ae0c003f903bb319d9341dae25385d4abf99df/include/ec_commands.h)
