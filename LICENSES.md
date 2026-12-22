# License map and external inputs

This repository contains components with different licenses. The root [LICENSE](LICENSE) is GPL-2.0-only and applies to original project material that does not carry a different notice. Existing SPDX identifiers and upstream copyright notices take precedence for their files.

| Component | License / notice |
|---|---|
| `Source/RedrixFingerprint.cpp` | GPL-2.0-only; [original GPL text](Source/LICENSE.GPL-2) |
| `Source/rx_fp_protocol.c`, `Source/rx_fp_protocol.h`, `Source/kmod-info.c` and protocol tests | BSD-3-Clause as declared in the individual file headers |
| ChromiumOS EC declarations and event reference source | Original BSD-style notices; [Source/LICENSE.chromiumos](Source/LICENSE.chromiumos) and [References/LICENSE.chromiumos](References/LICENSE.chromiumos) |
| Linux SPI, LPSS and EC reference source | Original per-file GPL-2.0-only, GPL-2.0 or GPL-2.0-or-later identifiers; do not remove their existing copyright headers |
| coreboot ACPI, serial IO, SPI and board reference | Original GPL notices where declared; retain upstream source attribution |
| Build and staging helpers | GPL-2.0-only under the root license, unless otherwise marked |

The reference tree records protocol and board inputs; it is not compiled wholesale into the driver. Existing file-specific license grants remain available. The local probe implements identity and read-only capability discovery, not fingerprint enrollment, matching or Touch ID.

## Separately supplied build dependencies

MacKernelSDK and a compatible ld64 toolchain must be supplied explicitly to `Source/build.py`. Their licenses continue to apply. No SDK archive, Apple KDK binary, prebuilt kext, machine-specific EFI, ROM or original device log is included here.

`Tools/enable_fingerprint.py` modifies only the staged EFI directory explicitly passed to it and takes the compiled probe through `--bundle`. The public repository does not supply a bootable EFI or personal SMBIOS identifiers.
