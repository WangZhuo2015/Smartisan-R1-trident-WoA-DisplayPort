param([Parameter(Mandatory)][ValidatePattern('^DP[0-9]+$')][string]$Label)
. "$PSScriptRoot\Board.ps1"
$case=Join-Path $PSScriptRoot $Label
$state=Get-Rt54Board
$id=Assert-Rt54Board $state -Running
$d=$state.drivers|Where-Object name -eq R1T544
if($d.state -ne 'Running' -or $d.sha256 -ne $targetPolicy.rt54){throw 'Running driver hash mismatch'}
Add-Type -Path "$PSScriptRoot\LinkEvents.cs","$PSScriptRoot\R1Negotiation.cs","$PSScriptRoot\RouteClient.cs"
$limit=[datetime]::UtcNow.AddSeconds(60)
while(!(Test-Path -LiteralPath "$case\ready.json")){
 if([datetime]::UtcNow -ge $limit){throw 'No live trace'}
 Start-Sleep -Milliseconds 250
}
$ready=Get-Content -LiteralPath "$case\ready.json" -Raw|ConvertFrom-Json
if($ready.ucm -ne $targetPolicy.ucm -or
   $ready.session -notlike "R1Dp-$Label-*" -or (Test-Path "$case\finish")){throw 'Wrong trace or UcmTcpciCx'}
$until=[datetime]::Parse($ready.start).ToUniversalTime().AddSeconds($ready.seconds-5)
if($until -lt [datetime]::UtcNow.AddSeconds(18)){throw 'No time for a trial'}
$client=$null
$listener=$null
$verdict='NO_START'
Save-Result $state "$Label\board-start.json"
try{
 $listener=[LinkEvents]::new($ready.session,$true)
 $client=[RouteClient]::new([Rt54]::Path($id),$case)
 $client.Preflight()
 if($listener.Finished -or $listener.Errors){throw 'ETW failure before trial'}
 [pscustomobject]@{utc=[datetime]::UtcNow.ToString('o');device=$id;session=$ready.session;stop=$until.ToString('o')} |
   ConvertTo-Json -Compress |Set-Content -LiteralPath "$case\route-ready.json" -Encoding ASCII
 Get-Content -LiteralPath "$case\route-ready.json"
 $verdict=$client.Observe($listener,$until.ToFileTimeUtc())
 "RT54 outcome $verdict"
}finally{
 if($client){$client.Dispose()}
 Set-Content -LiteralPath "$case\finish" -Value 'Route scope ended'
 if($listener){$listener.Dispose()}
 $after=Get-Rt54Board
 Save-Result $after "$Label\board-end.json"
 $h=if(Test-Path -LiteralPath "$case\route.bin"){(Get-FileHash "$case\route.bin").Hash}
 Save-Result ([ordered]@{result=$verdict;sha=$h;traceStatus=$listener.ProcessStatus;errors=$listener.Errors;events=$listener.Count}) "$Label\route-result.json"
 $null=Assert-Rt54Board $after -Running
}
