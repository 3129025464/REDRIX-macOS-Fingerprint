<p align="center">
  <img src="docs/assets/hero.svg" width="100%" alt="REDRIX macOS Fingerprint — Read-only MCU probing, source and porting notes" />
</p>

<p align="center">
  <strong>A testable fingerprint driver foundation, from GSPI transport to protocol decoding.</strong><br />
  HP Elite Dragonfly Chromebook · REDRIX · Intel x86_64
</p>

<p align="center">
  <a href="README.md">简体中文</a> · <strong>English</strong><br />
  <a href="docs/BUILD.md">Build</a> ·
  <a href="docs/PORTING.md">Porting</a> ·
  <a href="docs/ARCHITECTURE.md">Architecture</a> ·
  <a href="docs/VALIDATION.md">Validation</a> ·
  <a href="LICENSES.md">Licenses &amp; provenance</a>
</p>

<p align="center">
  <a href="https://github.com/3129025464/REDRIX-macOS-Fingerprint/actions/workflows/host-tests.yml"><img src="https://github.com/3129025464/REDRIX-macOS-Fingerprint/actions/workflows/host-tests.yml/badge.svg" alt="Host tests" /></a>
</p>

---

**REDRIX macOS Fingerprint** publishes the REDRIX fingerprint MCU transport, protocol decoder and macOS probe driver, with build scripts, host tests and porting notes. The current source baseline is **RedrixFingerprint 0.1.2**, focused on identifying the device and reading its declared capabilities reliably.

> [!IMPORTANT]
> **This is a read-only probe driver.** Fingerprint enrollment, template matching, Touch ID and unlocking are not implemented. All 39 host protocol scenarios passed; booting macOS on REDRIX, loading the driver and receiving actual sensor replies still require hardware verification.

## Current capabilities

| Layer | Implementation | Status |
| :--- | :--- | :--- |
| **Transport** | REDRIX GSPI and ChromiumOS EC Host Protocol v3 | Sources included; physical transport unverified |
| **Identity probing** | Command-version negotiation, sensor information and format descriptors | 32 host identity scenarios passed |
| **Capability probing** | Command-version queries and declared read-only capabilities | 7 host capability scenarios passed |
| **macOS integration** | Kext and IORegistry status reporting | Public source rebuild passed; hardware loading unverified |
| **Biometric features** | Enrollment, matching, Touch ID, unlocking | **Not implemented** |

```mermaid
flowchart LR
    A[RedrixFingerprint kext] --> B[GSPI transport]
    B --> C[EC Host Protocol v3]
    C --> D[Command-version negotiation]
    D --> E[Identity / format descriptors]
    D --> F[Read-only capabilities]
    E --> G[IORegistry probe status]
    F --> G
    classDef transport fill:#172e43,stroke:#59b9d2,color:#e9f8ff;
    classDef protocol fill:#2a2442,stroke:#a28ade,color:#f2edff;
    class A,B,C transport;
    class D,E,F,G protocol;
```

## Quick start

On **Linux x86_64 or WSL Debian**, prepare Python 3 and a C compiler, then run from the repository root:

```sh
python3 scripts/test_host.py
```

The tests verify protocol behavior with simulated responses. They require no macOS kernel SDK, do not access a physical sensor and do not capture fingerprints.

Inspect the kext build entry point:

```sh
python3 scripts/build.py --help
```

See the [build guide](docs/BUILD.md) for the toolchain, SDK and linker requirements.

## Explore the sources

| Entry point | Purpose |
| :--- | :--- |
| [`Source`](Source) | GSPI transport, protocol decoder, macOS kernel extension and build implementation |
| [`Source/PROTOCOL.md`](Source/PROTOCOL.md) | Protocol provenance, command versions and response layouts |
| [`Source/tests`](Source/tests) | Host protocol scenarios and failure paths |
| [`References`](References) | Board details and upstream protocol references |
| [`scripts`](scripts) · [`Tools`](Tools) | Build/test entry points and supporting tools |

## Porting workflow

| Stage | Check | Acceptance evidence |
| :--- | :--- | :--- |
| **01 · Identify the device** | ACPI path, parent, MCU and sensor combination | Hardware facts with sources |
| **02 · Check transport** | GSPI controller, chip select, clock, mode and timing | Replies from physical hardware |
| **03 · Check protocol** | Command versions, lengths, status codes and descriptors | Protocol scenarios and failure-path tests |
| **04 · Build the kext** | SDK, linker, declared dependencies and matching | Build logs and interface checks |
| **05 · Probe hardware** | macOS loading, IORegistry state and MCU responses | Observed probe results |

See the [porting guide](docs/PORTING.md). `ProbeStatus=identified` must be observed on the target machine. Even that status establishes only successful probing; it does not establish enrollment, matching or unlocking support.

## Validation progress

Local offline checks on the public sources and imported baseline on **December 23, 2026** included:

| Check | Result |
| :--- | :--- |
| Identity protocol | **32** scenarios passed |
| Read-only capability protocol | **7** scenarios passed |
| Complete public source rebuild | New `scripts/build.py` entry point passed; Mach-O and Info.plist are byte-identical to the original artifacts |
| Public test entry point | All **39** protocol scenarios passed again through `scripts/test_host.py` |
| Imported kext dependencies | **315/315** imports matched the corresponding providers |

Protocol tests cover normal replies, version negotiation, timeouts, lengths, duplicate entries, truncation and other error paths. The public sources have been fully rebuilt and interface checks passed; macOS hardware loading and sensor replies still require separate verification. See [validation notes](docs/VALIDATION.md).

## Distribution and licensing

This repository provides fingerprint sources, build methods, porting notes and scripts. Apple KDK provider binaries, complete EFI bundles, ROMs, machine identities and personal device logs are excluded.

Existing copyright headers, provenance and licenses are preserved. Consult individual files and [licenses & provenance](LICENSES.md). Supply a matching KDK locally when checking interfaces.

## Contributing

Transport, protocol decoder, build and device-matching patches and hardware reports are welcome. Please include:

1. Board, ACPI/controller details, OS and toolchain versions.
2. Tested commit, minimal reproduction steps and expected behavior.
3. Passed host or hardware checks, with unverified portions stated separately.
4. Logs with serial numbers, UUIDs, personal paths and biometric data removed.

The next hardware milestones are actual transport replies, macOS loading and IORegistry probe status. Enrollment, template matching and system login integration require separate implementations and validation.

Audio work is maintained separately in **[REDRIX macOS Audio](https://github.com/3129025464/REDRIX-macOS-Audio)**.

---

<p align="center">
  <sub>REDRIX macOS Fingerprint · Read-only probing, source &amp; porting notes.</sub><br />
  <sub>See <a href="Source/PROTOCOL.md">PROTOCOL.md</a> and <a href="LICENSES.md">LICENSES.md</a> for protocol sources and upstream attribution.</sub>
</p>
