# Exercise cleanup using a command double, private output folders and zero wait.
param([Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
$text=Get-Content -LiteralPath "$PSScriptRoot\..\Capture.ps1" -Raw
$fixture=$text.Replace('& logman.exe ','& Invoke-R1FakeLogger ')
if($fixture -match 'logman' -or ([regex]::Matches($fixture,'& Invoke-R1FakeLogger ')).Count -ne 3){throw 'Unexpected trace script'}
$path=Join-Path $Output 'capture-double.ps1'
Set-Content -LiteralPath $path -Value $fixture -Encoding ASCII
function Invoke-R1FakeLogger {
    $action=$args[0]
    $events.Add($action)
    $sessionName=if($action -eq 'create'){$args[2]}else{$args[1]}
    if($sessionName -notmatch '^R1Watch-[a-f0-9]{32}$' -or $args -notcontains '-ets'){throw 'Session'}
    if($action -eq 'create'){
        $providers=$args[[Array]::IndexOf($args,'-pf')+1]
        $target=$args[[Array]::IndexOf($args,'-o')+1]
        $names.Add($sessionName)
        if((Get-Content -LiteralPath $providers).Count -ne 3){throw 'Provider set'}
        Set-Content -LiteralPath $target -Value 'synthetic trace placeholder' -Encoding ASCII
    }elseif($sessionName -ne $names[0]){throw 'Session changed'}
    Set-Variable -Scope 1 -Name LASTEXITCODE -Value ([int]($fail -eq $action))
}
foreach($fail in 'none','create','query','stop'){
    $events=[System.Collections.Generic.List[string]]::new()
    $names=[System.Collections.Generic.List[string]]::new()
    $exception=$null
    try {& $path -Seconds 0 | Out-Null} catch {$exception=$_.Exception.Message}
    $expect=if($fail -eq 'create'){'create'}else{'create,query,stop'}
    if(($events -join ',') -ne $expect -or ($fail -eq 'none' -and $exception) -or
       ($fail -ne 'none' -and $exception -notlike "ETW $fail failed*")){throw "$fail $events $exception"}
}
Write-Output 'PASS capture control with mock CLI, including creation, query and stop failures'
