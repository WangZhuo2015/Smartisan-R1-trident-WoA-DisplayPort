# Smartisan R1 · DisplayPort on Windows ARM64

Experimental USB-C DisplayPort Alt Mode support for the Smartisan R1 on Windows ARM64. This source tree covers the board's TUSB544 switch and its integration with the Windows USB-C stack. The drivers target this board. The routing policy uses negotiated protocol fields without a monitor allowlist.

本项目研究如何让坚果 R1 的原生 Windows 桌面通过 USB-C 输出到外屏。Windows 和高通驱动完成 USB PD 协商，R1 板级代码根据插头方向、引脚分配和协商结果设置 TUSB544 的高速通道与 AUX 路由。通用性指同一块 R1 主板能按协议处理不同接收端，其他主板仍需核对电路和 ACPI 资源。

[阅读全文《坚果 R1 Windows ARM64 原生 DisplayPort 输出适配与实测》](STORY.md) · 从启动修复、AUX 排查、两台实屏出图到 4K60 和供电对照。实测记录截至 2026 年 12 月 30 日。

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

## 当前分支 · main

主线基于内核候选 N。它将 USB-C 协商与 R1 的板级开关控制分开。显示器名称、EDID、KVM 外设和固定等待时长均不作为路由条件。

1. [R1TypeC](typec/src/r1typec.c) 是限定到本板 PTCC 设备的 KMDF 上层过滤器。[接口处理](typec/src/relay.h) 按推定的 v1 接口布局传递请求。过滤器依赖特定的厂商接口，实机观察覆盖了本次使用的驱动组合，其他版本的布局与时序仍待核对。
2. [协议状态机](typec/src/mux.h) 汇合方向、通道模式和 DP Configure 应答。旧 USB Host 仍存在时暂缓路由，延迟期间收到同一模式的 HPD 高电平会使这次授权失效。新一轮有效协商可以重新授权。
3. [工作线程](typec/src/worker.h) 复核当前目标，再向 [RT54 v3](rt54/src/r1t544.c) 提交命令。RT54 通过 [SSDT](board/R1T544.asl) 获取 IC15 上地址为 `0x10` 的 I²C 资源，负责寄存器读写和恢复。命令一旦提交就不能保证赶在硬件写入前撤回。

### 回放能验证什么

[输入样本](typec/test/cases.json) 含 38 个场景，其中 28 个包含动作，10 个没有可用动作。每个动作只描述控制器代次、事件类型和协议所需的有限参数。`repeat` 表示重复执行一组动作。`expected` 中每行是展开后的事件序号、命令、控制值、AUX 值和传输次数。`4294967295` 代表回放结束。样本不含原始 ETL、绝对时间、屏幕能力表或设备序列号。

[回放器](typec/test/timeline.py) 根据这些动作构造测试消息。原始记录没有直接给出 PMIC 接口调用。回放中的包头、传输成功和部分 Host 通知来自模拟。`case-01`、`case-02` 对应两次历史出图的协议顺序，预期选择 CC2 四通道并在结束时恢复。`case-24`、`case-26` 检查控制器重叠期间不会使用过期授权写入。

测试还覆盖方向与引脚变化、缺包、应答错配、Host 更替、队列延迟和 I²C 故障。请参阅 [构建说明](BUILD.md) 运行。

## 许可证

项目自有代码按 [MIT 许可证](LICENSE) 发布。Windows、WDK、厂商驱动和系统固件由各自权利人授权。
