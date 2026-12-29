# Cross-compile in WSL, then link and make unsigned catalogs on Windows.
param(
    [Parameter(Mandatory)][string]$WdkRoot,
    [Parameter(Mandatory)][string]$SdkRoot,
    [Parameter(Mandatory)][string]$VCTools,
    [string]$KitVersion = '10.0.26100.0'
)
$ErrorActionPreference = 'Stop'
function Get-LinuxKitPath([string]$Path) {
    $absolute = (Resolve-Path -LiteralPath $Path).ProviderPath
    $linux = & wsl.exe -e wslpath -u $absolute.TrimEnd('\')
    if ($LASTEXITCODE -or -not $linux) { throw 'wslpath failed' }
    return $linux.Trim()
}
$WdkRoot = (Resolve-Path -LiteralPath $WdkRoot).ProviderPath
$VCTools = (Resolve-Path -LiteralPath $VCTools).ProviderPath
$work = Get-LinuxKitPath $PSScriptRoot
$wdk = Get-LinuxKitPath $WdkRoot
$sdk = Get-LinuxKitPath $SdkRoot
$vc = Get-LinuxKitPath $VCTools
$kmdf = "$WdkRoot\Lib\wdf\kmdf\ARM64\1.31"
$lib = "$WdkRoot\Lib\$KitVersion\km\ARM64"
$link = "$VCTools\bin\Hostx64\x64\link.exe"
$catalog = "$WdkRoot\bin\$KitVersion\x86\Inf2Cat.exe"
Push-Location -LiteralPath $PSScriptRoot
try {
    & wsl.exe --cd $work -e bash tools/compile.sh $wdk $sdk $vc $KitVersion
    if ($LASTEXITCODE) { throw "ARM64 compilation failed ($LASTEXITCODE)" }
    foreach ($name in 'r1t544','r1typec','r1watch') {
        $unit = if ($name -eq 'r1t544') { 'rt54' } else { 'typec' }
        if (!(Test-Path -LiteralPath "$unit\src\$name.c")) { continue }
        $out = "build\$name"
        & $link /nologo /machine:arm64 /driver /wx /subsystem:native,10.00 /entry:FxDriverEntry /nodefaultlib `
            /dynamicbase /nxcompat /guard:cf /opt:ref /opt:icf /release /Brepro /incremental:no /debug:full `
            "/pdb:$out\$name.pdb" "/pdbaltpath:$name.pdb" "/out:$out\pkg\$name.sys" "$out\$name.obj" `
            "$kmdf\wdfdriverentry.lib" "$kmdf\wdfldr.lib" "$lib\ntoskrnl.lib" "$lib\hal.lib" `
            "$lib\wdmguid.lib" "$lib\ntstrsafe.lib" "$lib\bufferoverflowfastfailk.lib"
        if ($LASTEXITCODE) { throw "ARM64 link failed for $name ($LASTEXITCODE)" }
        & $catalog "/driver:$PSScriptRoot\$out\pkg" /os:10_CO_ARM64
        if ($LASTEXITCODE) { throw "Inf2Cat failed for $name ($LASTEXITCODE)" }
        Write-Output "Unsigned package in $out\pkg"
    }
} finally { Pop-Location }
