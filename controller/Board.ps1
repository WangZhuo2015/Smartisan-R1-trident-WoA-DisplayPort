. "$PSScriptRoot\Target.ps1"
$ErrorActionPreference='Stop'
$ProgressPreference='SilentlyContinue'
if((Get-CimInstance Win32_Processor|Select-Object -First 1).Architecture -ne 12) {throw 'Expected ARM64'}
if(!('Rt54' -as [type])) {Add-Type -Path (Join-Path $PSScriptRoot 'Rt54.cs')}
$expectedDsdt=$targetPolicy.dsdt
$expectedSsdt=$targetPolicy.ssdt
$controller='ACPI\QCOM0220\F'
$peripheral='^ACPI\\(RONE0544|VEN_RONE&DEV_0544)\\1$'
function Save-Result($data,[string]$name) {
    $data | ConvertTo-Json -Depth 8 | Set-Content -Encoding UTF8 -LiteralPath (Join-Path $PSScriptRoot $name)
}
function Get-Rt54Board {
    $os=Get-CimInstance Win32_OperatingSystem
    $dsdt=[Rt54]::Dsdt()
    $ssdt=[Rt54]::Ssdt()
    $ssdtSha=if($ssdt.Length){[BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash($ssdt)).Replace('-','')}else{$null}
    $sha=[BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash($dsdt)).Replace('-','')
    $config=Get-ItemProperty -LiteralPath "HKLM:\SYSTEM\CurrentControlSet\Enum\$controller\Device Parameters\Instance\15"
    $devs=@(Get-PnpDevice -PresentOnly | Where-Object {
        $_.InstanceId -match $peripheral -or $_.InstanceId -in $controller,'ACPI\QCOM02F4\1','ACPI\QCOM021E\9','ACPI\MSHW1000\1' -or $_.Class -eq 'Display'
    })
    $rows=foreach($d in $devs){
        $prop=Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName DEVPKEY_Device_DevNodeStatus,DEVPKEY_Device_ProblemStatus,DEVPKEY_Device_DriverInfPath -ErrorAction SilentlyContinue
        $dn=($prop|Where-Object KeyName -eq DEVPKEY_Device_DevNodeStatus).Data
        $problem=($prop|Where-Object KeyName -eq DEVPKEY_Device_ProblemStatus).Data
        $inf=($prop|Where-Object KeyName -eq DEVPKEY_Device_DriverInfPath).Data
        [pscustomobject]@{
            id=$d.InstanceId; service=$d.Service; status=$d.Status; started=[bool]($dn -band 8)
            problem=[int]$d.ConfigManagerErrorCode; nt=if($null -ne $problem){'0x{0:X8}' -f $problem}else{$null}; inf=$inf
            ids=@($d.HardwareID)
        }
    }
    $drivers=foreach($d in (Get-CimInstance Win32_SystemDriver | Where-Object Name -in 'qci2c','R1T544')) {
        [pscustomobject]@{name=$d.Name;state=$d.State;sha256=if(Test-Path -LiteralPath $d.PathName){(Get-FileHash -LiteralPath $d.PathName).Hash}}
    }
    [pscustomobject]@{
        utc=[DateTime]::UtcNow.ToString('o'); boot=$os.LastBootUpTime.ToUniversalTime().ToString('o')
        build=$os.BuildNumber; dsdt=$sha; bytes=$dsdt.Length; ssdt=$ssdtSha; ssdtBytes=$ssdt.Length
        gpii=$config.GPII; opmode=$config.OpMode; qup=$config.QUPType
        devices=@($rows); drivers=@($drivers)
    }
}
function Assert-Rt54Board($board,[switch]$Running) {
    if($board.dsdt -ne $expectedDsdt -or $board.bytes -ne 247943) {throw "Unexpected DSDT $($board.dsdt)"}
    if($board.ssdt -ne $expectedSsdt -or $board.ssdtBytes -ne 169) {throw "Unexpected RT54 SSDT $($board.ssdt)"}
    if($board.gpii -ne 1 -or $board.opmode -ne 1 -or $board.qup -ne 1) {throw 'Unexpected IC15 settings'}
    $ic=$board.devices | Where-Object id -eq $controller
    if($ic.problem -ne 0 -or !$ic.started -or $ic.service -ne 'qci2c') {throw 'IC15 not running'}
    $rt=@($board.devices|Where-Object id -match $peripheral)
    if($rt.Count -ne 1){throw 'Expected a single ACPI RT54 device'}
    if($Running -and ($rt[0].problem -ne 0 -or !$rt[0].started -or $rt[0].service -ne 'R1T544')) {throw 'R1T544 not running'}
    $rt[0].id
}
