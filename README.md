# Smartisan R1 (trident) · DisplayPort on Windows ARM64

**English** · [简体中文](README.zh-CN.md)

This project adds native USB-C DisplayPort Alt Mode output to the Smartisan R1 (trident) running Windows on ARM (WoA). Windows and the Qualcomm drivers negotiate USB Power Delivery and DisplayPort Alt Mode. The R1 drivers use the negotiated plug orientation and pin assignment to route the high-speed lanes and AUX channel through the onboard TUSB544.

The routing policy has no monitor allowlist. Porting it to another board requires checking the wiring and ACPI resources.

## Hardware results

Windows recorded **3840 × 2160 at 60 Hz** twice on a 27-inch monitor, including once after a reboot. On a 32-inch monitor, the first external-only session ran at 4K30. The user later confirmed that 4K60 worked on that monitor too. The OS and graphics driver select the display mode.

[Technical report (Chinese)](STORY.md) · Boot recovery, AUX diagnostics, hardware tests, refresh rates and power measurements through December 30, 2026.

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

## Kernel routing on main

Candidate N separates USB-C negotiation from board-level switch control. Routing decisions do not depend on monitor names, EDID, KVM peripherals or fixed delays.

1. [R1TypeC](typec/src/r1typec.c) is a KMDF upper filter for the R1 PTCC device. The [relay](typec/src/relay.h) forwards requests using an inferred v1 vendor interface layout. Hardware observations cover the tested driver combination. Other versions may differ in layout or timing.
2. The [state machine](typec/src/mux.h) tracks orientation, lane mode and DP Configure acknowledgments. It defers routing while the previous USB host remains present. An HPD high event for the same mode during that delay invalidates the pending request. A fresh negotiation can authorize a new request.
3. The [worker](typec/src/worker.h) rechecks the target before submitting a command to [RT54 v3](rt54/src/r1t544.c). The [SSDT](board/R1T544.asl) assigns RT54 the I²C resource at address `0x10` on IC15. RT54 reads, writes and restores the registers. Once submitted, a command may reach the hardware before cancellation.

### Replay coverage

The [test data](typec/test/cases.json) contains 38 scenarios. Of these, 28 contain actions and 10 have no usable actions. Each action records a controller generation, event type and selected protocol fields. `repeat` repeats a group of actions. Each row in `expected` gives the expanded event index, command, control value, AUX value and transfer count. Index `4294967295` marks the end of replay. The data excludes raw ETL files, absolute timestamps, monitor capability tables and device serial numbers.

The [replay harness](typec/test/timeline.py) constructs messages from these actions. The original traces did not directly capture PMIC interface calls. The harness simulates packet headers, successful transfers and some host notifications.

- `case-01` and `case-02` follow the protocol sequences from two successful display sessions. Both should select four lanes on CC2 and restore the original route at the end.
- `case-24` and `case-26` check that overlapping controller lifetimes cannot trigger writes based on stale authorization.

Tests also cover orientation and pin changes, missing packets, mismatched acknowledgments, host replacement, queue delays and I²C faults.

## License

The project's own code is available under the [MIT License](LICENSE). Windows, the WDK, vendor drivers and firmware remain subject to their respective licenses.
