# Offline. No device I/O or live trace session.
param([string[]]$Etls=@())
$ErrorActionPreference='Stop'
$dir=$PSScriptRoot
Add-Type -Path (Join-Path $dir 'LinkEvents.cs'),(Join-Path $dir 'R1Negotiation.cs')
function Test-PathChoice([int]$cc,[int]$pin,[int]$reply,[int]$expected,[int]$port=1){
    $p=[R1Negotiation]::new()
    $t=[datetime]::UtcNow.ToFileTimeUtc()
    $inputs=@(
        [LinkEvents+Item]@{Kind='cc';Time=$t;Port=1;Value=$cc},
        [LinkEvents+Item]@{Kind='enter';Time=$t+1;Port=1;Value=1;Extra=1},
        [LinkEvents+Item]@{Kind='configure';Time=$t+2;Port=1;Value=(6+256*$pin);Extra=1},
        [LinkEvents+Item]@{Kind='reply';Time=$t+3;Port=$port;Value=$reply;Extra=1}
    )
    $results=foreach($m in $inputs){$p.Feed($m)}
    if(($results -join ',') -ne "0,0,0,$expected" -or $p.Feed($inputs[-1])){throw "Bad route cc=$cc pin=$pin reply=$reply port=$port"}
}
foreach($side in @(1,2)){
    $codes=if($side -eq 1){@(0x11,0x12,0x13,2,6)}else{@(0x14,0x18,0x1c,8,9)}
    foreach($c in $codes){
        Test-PathChoice $c 4 1 (2+$side)
        Test-PathChoice $c 8 1 (4+$side)
        Test-PathChoice $c 16 1 (2+$side)
        foreach($r in @(0,2,3)){Test-PathChoice $c 4 $r 0}
        foreach($pin in @(0,2,12,20,32)){Test-PathChoice $c $pin 1 0}
        Test-PathChoice $c 4 1 0 2
    }
}
foreach($cc in @(0,1,4,10,0x10,0x15,0x1f,0x32,0xff)){Test-PathChoice $cc 4 1 0}
'129 orientation, pin, reply and cross-port cases OK'
foreach($file in $Etls){
    $tr=[LinkEvents]::new((Resolve-Path -LiteralPath $file).Path,$false)
    $p=[R1Negotiation]::new()
    $trigger=@()
    try{
        if(!$tr.Wait(20000) -or $tr.ProcessStatus -or $tr.Errors){throw "Trace processing error"}
        while($null -ne ($m=$tr.Next())){
            $r=$p.Feed($m)
            if($r){$trigger+=$r}
        }
        if($trigger.Count -ne 1 -or $trigger[0] -ne 4){throw "Unexpected route $trigger"}
        "Replay $($tr.Count) events, CC$($p.Side) pin mask $($p.Pin) one gated route."
    }finally{$tr.Dispose()}
}
