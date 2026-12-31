# Smartisan R1 (trident) · DisplayPort on Windows ARM64

**English** · [简体中文](README.zh-CN.md)

This project adds native USB-C DisplayPort Alt Mode output to the Smartisan R1 (trident) running Windows on ARM (WoA). Windows and the Qualcomm drivers negotiate USB Power Delivery and DisplayPort Alt Mode. The R1 drivers use the negotiated plug orientation and pin assignment to route the high-speed lanes and AUX channel through the onboard TUSB544.

The routing policy has no monitor allowlist. Porting it to another board requires checking the wiring and ACPI resources.

## Hardware results

Windows recorded **3840 × 2160 at 60 Hz** twice on a 27-inch monitor, including once after a reboot. On a 32-inch monitor, the first external-only session ran at 4K30. The user later confirmed that 4K60 worked on that monitor too. The OS and graphics driver select the display mode.

[Technical report (Chinese)](https://github.com/WangZhuo2015/Smartisan-R1-trident-WoA-DisplayPort/blob/main/STORY.md) · Boot recovery, AUX diagnostics, hardware tests, refresh rates and power measurements through December 30, 2026.

## Branches

| Branch | Components | Hardware results |
| --- | --- | --- |
| `main` | R1TypeC 0.1.0.3 and RT54 v3, kernel routing | 32-inch monitor, CC2 orientation. First recorded at 4K30, later reported working at 4K60. |
| `debug` | R1Watch, an observation filter | Captured USB host interface arrival on the R1. The filter does not control the TUSB544. |
| `stable` | RT54 v2 and a user-mode ETW controller | Mirrored output on a 27-inch monitor. The original setup reproduced output after a reboot. Device-specific settings are omitted. |

The Windows extension packages on `main` and `debug` share an ExtensionId. Use only one in a device stack. The controller on `stable` must not drive the same switch as `main` at the same time.

`stable` preserves the known working DP7 configuration. Reverse plug orientation, sustained output, repeated hot-plugging, net charging while connected, extended desktop and sleep/resume still need hardware testing.

## Build and test

See the [build and test guide (Chinese)](BUILD.md). You can run offline tests and build ARM64 packages on a PC without connecting the phone. Firmware, Windows images, vendor drivers, certificates and hardware logs are excluded.

The test phone experienced black screens and reboots during USB controller re-enumeration. The cause remains unresolved. Offline replay cannot verify electrical signals, AUX responses, link training or visible output.

## DP7 baseline on stable

This branch preserves the original v2 driver in `rt54/src`, the SSDT source in `board` and the C# negotiation, routing, readback and restore logic in `controller`. The public copy omits device-specific settings, signed packages and boot images. It cannot restore the original phone on its own.

### Offline tests

Run `.\controller\Test-LinkEvents.ps1` in Windows PowerShell to check 129 simulated negotiations. To test local ETL files expected to produce exactly one four-lane CC2 route, pass their paths with `-Etls`. This test does not open the switch device.

### Original hardware procedure

These steps apply to an R1 with matching ACPI and IC15 settings and RT54 v2 already running. Routing writes to the switch. Restarting IC15 while it is active can cause a Windows bug check.

1. Copy `controller/target.example.json` to `target.local.json` in the same directory. Enter the verified device name and administrator SID. Supply independently verified SHA-256 hashes for the DSDT, RT54 SSDT, `qci2c.sys`, `qcGPI.sys`, `UcmTcpciCx.sys` and the running `r1t544.sys`. Keep this file local.
2. In an elevated Windows PowerShell window on the phone, run `.\controller\Observe-DP.ps1 -Label DP1 -Realtime`. Use a fresh label consisting of `DP` and digits for each run.
3. In a second elevated window, run `.\controller\Start-Route.ps1 -Label DP1` with the same label. Wait for `route-ready.json` to indicate readiness before connecting the monitor. The controller enables routing briefly after a matching negotiation, then attempts to restore the previous state.
4. Keep `controller/DP1` local. Its records may contain EDID, device instances, timestamps and system information.

## License

The project's own code is available under the [MIT License](LICENSE). Windows, the WDK, vendor drivers and firmware remain subject to their respective licenses.
