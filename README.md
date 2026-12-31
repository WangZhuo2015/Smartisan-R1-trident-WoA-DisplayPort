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

## Interface observation on debug

Candidate M checks whether the Windows USB-C driver queries the expected PTCC interface and whether host enumeration finishes before the query. [R1Watch](typec/src/r1watch.c) records inputs and return status without replacing interface functions or sending RT54 commands. Loading the filter changes the device stack.

`Test.ps1` uses simulated device and logging commands. It also writes and decodes synthetic events in a private ETW session on the PC. Hardware logs are excluded.

On a test device with R1Watch installed, run `typec/Capture.ps1` from an elevated PowerShell window to capture 12 seconds of ETW events. Decode the file locally with 64-bit Python for Windows using `python -B typec/Decode.py <local-file.etl>`. Keep the capture directory and raw decoded output out of public issues.

| Field in `watch.instances[].pairs` | Meaning |
| --- | --- |
| `inputCompatible` | The query version, layout and input slots match expectations. |
| `returnedV1` | The query succeeded and the returned v1 table and alert callback match expectations. |
| `compatibleAfterWatch` | The pair completed in one D0 cycle, host enumeration preceded the query and the relevant records show no sequence gaps. |

If no observation events appear, interface status remains unknown. These checks cannot confirm physical display output.

## License

The project's own code is available under the [MIT License](LICENSE). Windows, the WDK, vendor drivers and firmware remain subject to their respective licenses.
