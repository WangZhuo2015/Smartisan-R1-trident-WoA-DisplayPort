# Smartisan R1 · DisplayPort on Windows ARM64

Experimental USB-C DisplayPort Alt Mode support for the Smartisan R1 on Windows ARM64. This source tree covers the board's TUSB544 switch and its integration with the Windows USB-C stack. The drivers target this board. The routing policy uses negotiated protocol fields without a monitor allowlist.

本项目研究如何让坚果 R1 的原生 Windows 桌面通过 USB-C 输出到外屏。Windows 和高通驱动完成 USB PD 协商，R1 板级代码根据插头方向、引脚分配和协商结果设置 TUSB544 的高速通道与 AUX 路由。通用性指同一块 R1 主板能按协议处理不同接收端，其他主板仍需核对电路和 ACPI 资源。

## 三条分支

| 分支 | 用途 | 证据和边界 |
| --- | --- | --- |
| `main` | 内核路由开发，R1TypeC 配合 RT54 v3 | 支持离线回放，具备写硬件的能力。尚未验证实机出图 |
| `debug` | R1Watch 观察 USB-C 接口请求、返回值和 Host 状态 | 不控制 TUSB544。通过主机模拟测试，仍需核对真实驱动栈 |
| `stable` | 保留已出图的 RT54 v2 与用户态 ETW 控制器 | 原始实验在一台 27 英寸屏上镜像出图，重启后复现过一次。这里是去除机器配置的源码副本 |

`main` 与 `debug` 的 Windows 扩展包使用相同 ExtensionId，在同一个设备栈中二选一。`stable` 由用户态控制路由，不能与 `main` 同时控制同一芯片。分支名 `stable` 表示可追溯的出图基线。两种插头方向、持续显示、32 英寸外屏、扩展桌面和休眠恢复仍需实机验证。

## 使用范围

从 [构建与测试说明](BUILD.md) 开始。可在 PC 上完成回放和 ARM64 构建，无需插入手机。源码树不分发固件、Windows 镜像、厂商驱动、证书或现场日志。原机曾在 USB 控制器重建期间出现黑屏和重启，尚未证实根因。通过回放不能推断真实电气信号、AUX 读回、链路训练或屏幕内容。

## 当前分支 · stable

这条分支取自 DP7。`rt54/src` 包含原始 v2 驱动，`board` 提供 SSDT 源码，`controller` 中的 C# 代码执行协商判断、路由、读取和恢复。公开副本没有与设备绑定的配置、签名包或引导镜像，不能直接用于恢复原机。

### 离线验证

在 Windows PowerShell 中运行 `.\controller\Test-LinkEvents.ps1` 即可检查 129 组模拟协商。要检查自己已有的、预期只有一次 CC2 四通道路由的 ETL，可用 `-Etls` 传入本地文件路径。该测试不打开芯片。

### 原实验的运行顺序

这段说明用于复核已经配置好的实验设备。目标必须是具备相同 ACPI 和 IC15 设置的 R1，RT54 v2 已在运行。实际路由会写芯片，热重启 IC15 可能引起蓝屏。

1. 把 `controller/target.example.json` 复制为同目录的 `target.local.json`。在本机填写已核实的设备名和管理员账户 SID。其余字段均为独立核实的 SHA-256，分别对应 DSDT、RT54 SSDT、qci2c.sys、qcGPI.sys、UcmTcpciCx.sys 和实际运行的 r1t544.sys。不要提交该文件。
2. 在手机的管理员 Windows PowerShell 中运行 `.\controller\Observe-DP.ps1 -Label DP1 -Realtime`。每次使用全新的 `DP` 加数字标签。
3. 在另一个同权限窗口运行 `.\controller\Start-Route.ps1 -Label DP1`，等待 `route-ready.json` 的就绪信息，再连接外屏。两者使用同一标签。控制器只在匹配的协商后短时接通，最后尝试恢复。
4. `controller/DP1` 中的记录可能含 EDID、设备实例、时间和系统信息。请保留在本机。

## 许可证

项目自有代码按 [MIT 许可证](LICENSE) 发布。Windows、WDK、厂商驱动和系统固件由各自权利人授权。
