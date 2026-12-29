# 从源码构建与离线测试

三个分支共用以下入口。请在对应分支的仓库根目录运行。构建只会生成未签名的文件，不会安装驱动、切换设备、联网下载或更改手机。

## Windows 主机

验证环境使用 x64 Windows、Visual Studio 2022 Build Tools 的 MSVC 14.44、Windows SDK 和 WDK 10.0.26100.0、KMDF 1.31、Python 3.11 及以上。ARM64 目标还需要 WSL 中的 Bash、Clang 18 和标准的 `wslpath`。源码、SDK 和 WDK 目录应能从默认 WSL 发行版访问。

在 x64 Developer PowerShell 中，将 `WDK_ROOT` 指向含 `Include`、`Lib` 和 `bin` 的驱动开发包目录。若 WDK 已并入同版本 Windows SDK，可用相同根目录。以下变量都在本机设置，路径不需要写进源码。

```powershell
$kits = @{ SdkRoot = $env:WindowsSdkDir; VCTools = $env:VCToolsInstallDir }
.\Test.ps1 @kits
.\Build.ps1 @kits -WdkRoot $env:WDK_ROOT
```

- `Test.ps1` 编译并执行 x64 单元测试。`stable` 用 PowerShell 和 C# 验证协商逻辑，`debug` 用合成事件测试进程私有 ETW 会话，`main` 用匿名协议样本回放。无需连接手机。
- `Build.ps1` 交叉编译 ARM64 内核对象，再用 Windows 链接器和 Inf2Cat 生成 `build/<驱动名>/pkg`。`main` 构建 `r1typec`、`r1t544` 两个包，`debug` 构建 `r1watch`，`stable` 构建 `r1t544`。构建目录在切换分支后仍可保留旧文件，请按分支区分。
- `board/R1T544.asl` 是 R1 的独立 ACPI 源文件，可用 ACPICA iASL 验证。它依赖系统的 `_SB.PEP0`、`_SB.IC15`，不包含启动镜像。`debug` 观察驱动不使用该表。

## Linux 或 WSL

安装 Bash、Clang、相应的 Sanitizer 运行库和 Python 3 后运行以下命令。

```sh
bash tools/test.sh
```

该入口在 AddressSanitizer 和 UndefinedBehaviorSanitizer 下执行本分支的可移植测试。Windows 专有的 C# 和 ETW 测试请用 `Test.ps1`。

## 分享前

每次克隆只会获得源码、测试和说明。硬件日志、EDID、内存转储、签名材料、设备配置、固件和构建目录均留在本机。新文件默认忽略，加入新源码前检查 `git status --ignored` 和 `git diff --cached`。不要把整个实验工作区、`.git` 目录或测试输出打包上传。
