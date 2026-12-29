# Optional, on R1 only. This creates one short ETL and closes its own
# session. It never installs a driver or changes the USB or display mode.
param([int]$Seconds=12)
$ErrorActionPreference='Stop'
$session='R1Watch-'+[Guid]::NewGuid().ToString('N')
$dir=(New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot $session)).FullName
$file=Join-Path $dir 'watch.etl'
$list=Join-Path $dir 'providers.txt'
# R1Watch, the R1 UcmTcpciCx WPP provider and the UCX Host keyword.
@('{23fbfcf1-0b8a-4035-ba59-7bb4634c0172} 0x1 0x04',
  '{8deaea72-4c63-49a4-9b8b-25da24dae056} 0xffffffff 0x05',
  '{36da592d-e43a-4e28-af6f-4bc57c5a11e8} 0x00000200 0x04') |
    Set-Content -LiteralPath $list -Encoding ASCII
& logman.exe create trace $session -ets -pf $list -o $file -f bin -bs 64 -nb 16 64 -ft 00:00:01 -ct system
if($LASTEXITCODE){throw "ETW create failed $LASTEXITCODE"}
try {
    & logman.exe query $session -ets | Set-Content -LiteralPath "$dir\session.txt" -Encoding UTF8
    if($LASTEXITCODE){throw "ETW query failed $LASTEXITCODE"}
    Write-Output "Collecting $Seconds seconds in $dir"
    Start-Sleep -Seconds $Seconds
} finally {
    & logman.exe stop $session -ets
    if($LASTEXITCODE){throw "ETW stop failed for $session ($LASTEXITCODE)"}
}
Get-FileHash -LiteralPath $file -Algorithm SHA256
