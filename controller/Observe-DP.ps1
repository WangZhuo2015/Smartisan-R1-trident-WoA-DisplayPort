param([Parameter(Mandatory)][ValidatePattern('^DP[0-9]+$')][string]$Label,
      [ValidateRange(15,600)][int]$Seconds=260, [switch]$DisplayOnly,[switch]$Realtime,[switch]$ReadEdid)
. "$PSScriptRoot\Common.ps1"
. "$PSScriptRoot\Trace.ps1"
$dir=(New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot $Label)).FullName
$state=Get-Ic15State
Save-Json $state "$dir\before.json"
Assert-OriginalStack $state 1
if(!($state.Devices|Where-Object {$_.Id -eq $target -and $_.Started -and !$_.Problem})){throw 'IC15 not started'}
$ucm=(Get-FileHash -LiteralPath "$env:windir\System32\drivers\UcmTcpciCx.sys").Hash
if($ucm -ne $targetPolicy.ucm){throw 'UcmTcpciCx build mismatch'}
$session='R1Dp-'+$Label+'-'+[guid]::NewGuid().ToString('N').Substring(0,8)
$pf=Join-Path $dir 'providers.txt'
$traceProviders=@('{8deaea72-4c63-49a4-9b8b-25da24dae056} 0xffffffff 0x05',
  '{a77e292c-44cf-4821-907a-93ac09231a2d} 0xffffffff 0x05',
  '{af531841-da56-4e11-87ee-1d4f673bc873} 0xffffffff 0x05',
  '{e55d560e-55fa-47c3-a3ec-2aa0c319c2ef} 0xffffffff 0x05',
  '{802ec45a-1e99-4b83-9920-87c98277ba9d} 0x10001 0x04',
  '{ef49a24a-40cd-46d0-8a8a-3623b7a18969} 0x00000001 0x05',
  '{f0eee77f-2b57-43a3-82e9-20f0f02331e1} 0x00000001 0x05')
# A fast register watch can fill the circular trace with thousands of GPI records/sec.
if($DisplayOnly){$traceProviders=$traceProviders | Where-Object {$_ -notmatch '^\{(f0eee77f|ef49a24a)-'}}
$traceProviders | Set-Content -LiteralPath $pf -Encoding ASCII
function Save-ActiveEdid([string]$instance){
 if((Test-Path -LiteralPath "$dir\external-edid.bin") -or $instance -like 'DISPLAY\@@@0000\*'){return}
 try{
  $method=Get-CimInstance -Namespace root\wmi -ClassName WmiMonitorDescriptorMethods -OperationTimeoutSec 3 |
    Where-Object {$_.InstanceName -eq $instance -and $_.Active} | Select-Object -First 1
  if(!$method){return}
  $got=Invoke-CimMethod -InputObject $method -MethodName WmiGetMonitorRawEEdidV1Block -Arguments @{BlockId=[byte]0} -OperationTimeoutSec 3
  [byte[]]$bytes=$got.BlockContent
  if($got.ReturnValue -ne 0 -or $bytes.Count -ne 128 -or [BitConverter]::ToString($bytes,0,8) -ne '00-FF-FF-FF-FF-FF-FF-00' -or
       (($bytes|Measure-Object -Sum).Sum % 256) -ne 0){throw 'Invalid live base EDID'}
  [io.file]::WriteAllBytes("$dir\external-edid.bin",$bytes)
  [pscustomobject]@{utc=[datetime]::UtcNow.ToString('o');instance=$instance;extensions=$bytes[126];sha=(Get-FileHash "$dir\external-edid.bin").Hash}|
    ConvertTo-Json | Set-Content "$dir\external-edid.json" -Encoding UTF8
 }catch{
  $_.Exception.Message|Add-Content -LiteralPath "$dir\edid-errors.txt" -Encoding UTF8
 }
}
function Add-MonitorSample {
 $utc=[DateTime]::UtcNow
 $err=$null
 $mon=@()
 try{
  $mon=@(Get-CimInstance -Namespace root\wmi -ClassName WmiMonitorID -ErrorAction Stop |
    ForEach-Object {[pscustomobject]@{instance=$_.InstanceName;active=$_.Active;name=(-join ($_.UserFriendlyName|Where-Object {$_}|ForEach-Object {[char]$_}))}})
 }catch{$err=$_.Exception.Message}
 if($ReadEdid){foreach($m in $mon){if($m.active){Save-ActiveEdid $m.instance}}}
 [pscustomobject]@{utc=$utc.ToString('o');ft=$utc.ToFileTimeUtc();monitors=$mon;error=$err} |
  ConvertTo-Json -Depth 5 -Compress | Add-Content -LiteralPath "$dir\monitors.ndjson" -Encoding UTF8
}
[void][Ic15Native]::SetThreadExecutionState(2147483651)
try{
 $etl=Join-Path $dir 'display.etl'
 $options=if($Realtime){@('-rt','-f','bin')}else{@('-f','bincirc','-max','128')}
 $started=@(& logman.exe create trace $session -ets -pf $pf -o $etl @options -bs 64 -nb 16 96 -ft 00:00:01 -ct system 2>&1)
 if($LASTEXITCODE -ne 0){throw "ETW start failed: $started"}
 try {
  Confirm-Ic15Trace $dir $session
  $q=Get-Content -LiteralPath "$dir\logman-ready.txt" -Raw -Encoding UTF8
  foreach($line in (Get-Content -LiteralPath $pf)) {
   $id=$line.Substring(1,36)
   if(!$q.ToLowerInvariant().Contains($id)){throw "Provider not enabled $id"}
  }
  Add-MonitorSample
  $timer=[Diagnostics.Stopwatch]::StartNew()
  [pscustomobject]@{start=[DateTime]::UtcNow.ToString('o');seconds=$Seconds;session=$session;ucm=$ucm} |
    ConvertTo-Json -Compress | Set-Content -LiteralPath "$dir\ready.json" -Encoding ASCII
  Get-Content -LiteralPath "$dir\ready.json"
  while($timer.Elapsed.TotalSeconds -lt $Seconds){
   if($DisplayOnly){[void][Ic15Native]::SetThreadExecutionState(3)}
   Start-Sleep -Milliseconds 1800
   Add-MonitorSample
   if(Test-Path -LiteralPath "$dir\finish"){break}
  }
  Record-Marker $dir 'end'
 }finally{Stop-Ic15Trace $dir $session}
 $s=Get-Ic15State
 Save-Json $s "$dir\after.json"
 Show-CaseResult $s
 Get-PnpDevice -PresentOnly -Class Monitor | Select-Object InstanceId,Status,FriendlyName | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath "$dir\pnp-monitors.json" -Encoding UTF8
 (Get-FileHash -LiteralPath $etl).Hash | Set-Content -LiteralPath "$dir\trace.sha256" -Encoding ASCII
} finally {[void][Ic15Native]::SetThreadExecutionState(2147483648)}
