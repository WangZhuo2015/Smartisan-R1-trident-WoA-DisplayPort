# Smartisan R1 · DisplayPort on Windows ARM64

Experimental USB-C DisplayPort Alt Mode support for the Smartisan R1 on Windows ARM64. This source tree covers the board's TUSB544 switch and its integration with the Windows USB-C stack. The drivers target this board. The routing policy uses negotiated protocol fields without a monitor allowlist.

本项目研究如何让坚果 R1 的原生 Windows 桌面通过 USB-C 输出到外屏。Windows 和高通驱动完成 USB PD 协商，R1 板级代码根据插头方向、引脚分配和协商结果设置 TUSB544 的高速通道与 AUX 路由。通用性指同一块 R1 主板能按协议处理不同接收端，其他主板仍需核对电路和 ACPI 资源。

[阅读全文《坚果 R1 Windows ARM64 原生 DisplayPort 输出适配与实测》](https://github.com/WangZhuo2015/Smartisan-R1-trident-WoA-DisplayPort/blob/main/STORY.md) · 从启动修复、AUX 排查、两台实屏出图到 4K60 和供电对照。实测记录截至 2026 年 12 月 30 日。

**4K60 实测**　27 英寸屏有两次 4K60 系统记录。32 英寸屏首次接入主线时记录为 4K30，随后使用者确认 4K60 正常。仓库保留实机安装的 R1TypeC 0.1.0.3 与 RT54 v3 源码。显示模式由系统和显卡驱动选择。

## 三条分支

| 分支 | 用途 | 证据和边界 |
| --- | --- | --- |
| `main` | 内核路由开发，R1TypeC 配合 RT54 v3 | 32 英寸屏，CC2。首次仅外屏 4K30，后续反馈 4K60 可用 |
| `debug` | R1Watch 观察 USB-C 接口请求、返回值和 Host 状态 | 不控制 TUSB544。已在 R1 实机记录 Host 接口到达，不切换路由 |
| `stable` | 保留已出图的 RT54 v2 与用户态 ETW 控制器 | 原始实验在 27 英寸屏上镜像出图（Windows 记录 4K60），重启后复现过一次。这里是去除机器配置的源码副本 |

`main` 与 `debug` 的 Windows 扩展包使用相同 ExtensionId，在同一个设备栈中二选一。`stable` 由用户态控制路由，不能与 `main` 同时控制同一芯片。分支名 `stable` 表示可追溯的出图基线。反向插头、长期连续显示、反复热插拔、带屏净充电、扩展桌面和休眠恢复仍需实机验证。

## 使用范围

从 [构建与测试说明](BUILD.md) 开始。可在 PC 上完成回放和 ARM64 构建，无需插入手机。源码树不分发固件、Windows 镜像、厂商驱动、证书或现场日志。原机曾在 USB 控制器重建期间出现黑屏和重启，尚未证实根因。通过回放不能推断真实电气信号、AUX 读回、链路训练或屏幕内容。

## 当前分支 · debug

本分支来自观察包 M，便于确定 Windows USB-C 驱动是否发起了预期的 PTCC 接口查询，以及查询前的 Host 清点是否完成。`typec/src/r1watch.c` 记录输入和返回状态，不替换接口函数，也不向 RT54 发命令。加载过滤器本身会改变设备栈。

`Test.ps1` 使用模拟的设备和日志命令，另在 PC 内用私有 ETW 会话写入并解码合成数据。由真实设备采集的日志不随仓库提供。

若已有安装了观察驱动的测试机，`typec/Capture.ps1` 可以在管理员 PowerShell 中采集 12 秒的 ETW。把输出留在本机，使用 64 位 Windows Python 执行 `python -B typec/Decode.py <本地ETL文件>`。请勿把采集目录或原始解码结果上传到公开问题区。

| `watch.instances[].pairs` 中的字段 | 含义 |
| --- | --- |
| `inputCompatible` | 查询的版本、布局和输入槽位符合预期 |
| `returnedV1` | 完成成功，返回的 v1 表与告警入口符合预期 |
| `compatibleAfterWatch` | 配对在同一 D0 周期完成，查询前已清点 Host，相关记录未见序号缺口 |

若没有观察事件，接口状态仍未知。上述判定只能说明观察到的接口条件，不能证明物理外屏已连通。

## 许可证

项目自有代码按 [MIT 许可证](LICENSE) 发布。Windows、WDK、厂商驱动和系统固件由各自权利人授权。
