# Run host-side tests. No device connection, driver installation or live capture.
param(
    [Parameter(Mandatory)][string]$SdkRoot,
    [Parameter(Mandatory)][string]$VCTools,
    [string]$KitVersion = '10.0.26100.0'
)
$ErrorActionPreference = 'Stop'
$SdkRoot = (Resolve-Path -LiteralPath $SdkRoot).ProviderPath
$VCTools = (Resolve-Path -LiteralPath $VCTools).ProviderPath
$cl = "$VCTools\bin\Hostx64\x64\cl.exe"
$bin = (New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot ('build\tests\' + [guid]::NewGuid().ToString('N')))).FullName
function Build-HostTest([string]$Unit,[string]$Name) {
    $flags = @('/nologo','/std:c17','/W4','/WX','/O2','/MT','/utf-8','/D_CRT_SECURE_NO_WARNINGS',
        "/I$VCTools\include","/I$SdkRoot\Include\$KitVersion\ucrt","/I$SdkRoot\Include\$KitVersion\shared",
        "/I$SdkRoot\Include\$KitVersion\um","$PSScriptRoot\$Unit\test\$Name.c",
        "/Fe$bin\$Name.exe","/Fo$bin\$Name.obj",'/link',"/LIBPATH:$VCTools\lib\x64",
        "/LIBPATH:$SdkRoot\Lib\$KitVersion\ucrt\x64","/LIBPATH:$SdkRoot\Lib\$KitVersion\um\x64")
    & $cl @flags
    if ($LASTEXITCODE) { throw "Compilation failed for $Name" }
}
function Invoke-HostTest([string]$File) {
    & $File @args
    if ($LASTEXITCODE) { throw "Test failed for $File" }
}
if (Test-Path "$PSScriptRoot\rt54\src\r1t544.c") {
    foreach ($name in 'test_probe','test_route') {
        Build-HostTest rt54 $name
        Invoke-HostTest "$bin\$name.exe"
    }
}
if (Test-Path "$PSScriptRoot\controller\Test-LinkEvents.ps1") {
    & "$PSScriptRoot\controller\Test-LinkEvents.ps1"
    Write-Output 'PASS synthetic DP negotiations'
} elseif (Test-Path "$PSScriptRoot\typec\src\r1watch.c") {
    & "$PSScriptRoot\typec\test\check_capture.ps1" -Output $bin
    Build-HostTest typec test_observer
    Build-HostTest typec private_etw
    foreach ($mode in 'basic','provider-fail','driver-fail','host-fail','inventory-fail','old-host','host-race') {
        Invoke-HostTest "$bin\test_observer.exe" $mode
        Write-Output "PASS $mode"
    }
    Invoke-HostTest python -B "$PSScriptRoot\typec\test\test_decode.py" $bin
} elseif (Test-Path "$PSScriptRoot\typec\src\r1typec.c") {
    foreach ($name in 'contract','adapter','work','worker','replay') {
        Build-HostTest typec $name
        if ($name -ne 'replay') { Invoke-HostTest "$bin\$name.exe" }
    }
    Invoke-HostTest python -B "$PSScriptRoot\typec\test\portable.py" "$bin\replay.exe"
    Invoke-HostTest python -B "$PSScriptRoot\typec\test\handoff.py" "$bin\replay.exe"
} else { throw 'Unknown source layout' }
