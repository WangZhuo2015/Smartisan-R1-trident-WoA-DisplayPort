function Record-Marker($dir,$label) {
 $t=[DateTime]::UtcNow
 [pscustomobject]@{utc=$t.ToString("o");filetime=$t.ToFileTimeUtc();tick=[Environment]::TickCount;step=$label}|ConvertTo-Json -Compress|Add-Content -LiteralPath "$dir\steps.ndjson" -Encoding ASCII
}
function Show-CaseResult($s) {
 [pscustomobject]@{
   Utc=$s.Utc;IC15=$s.Params;Device=($s.Devices|Where-Object Id -eq $target)
   NeighborsOK=(Test-Neighbors $s);Drivers=@($s.Drivers|ForEach-Object {"$($_.Name)=$($_.State)"})
 }|ConvertTo-Json -Depth 5 -Compress
}
function Stop-Ic15Trace([string]$dir,[string]$session) {
 try {
  & logman.exe query $session -ets | Set-Content -LiteralPath "$dir\logman-final.txt" -Encoding UTF8
 }finally{
  $end=@(& logman.exe stop $session -ets 2>&1)
  $ec=$LASTEXITCODE
  $end|Set-Content -LiteralPath "$dir\logman-stop.txt" -Encoding UTF8
  if($ec -ne 0){throw "Stop session $session failed, exit $ec"}
 }
}
function Confirm-Ic15Trace([string]$dir,[string]$session) {
 Start-Sleep -Milliseconds 1050
 $query=@(& logman.exe query $session -ets 2>&1)
 $rc=$LASTEXITCODE
 $query|Set-Content -LiteralPath "$dir\logman-ready.txt" -Encoding UTF8
 if($rc -ne 0){throw 'ETW query failed'}
 Record-Marker $dir 'trace-ready'
}
