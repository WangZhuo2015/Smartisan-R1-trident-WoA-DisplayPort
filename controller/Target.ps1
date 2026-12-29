# Validate the intended phone and the pinned stack before opening a device.
$ErrorActionPreference = 'Stop'
$policyPath = Join-Path $PSScriptRoot 'target.local.json'
if (!(Test-Path -LiteralPath $policyPath -PathType Leaf)) {
    throw 'Missing target.local.json. See the stable branch README.'
}
$targetPolicy = Get-Content -LiteralPath $policyPath -Raw | ConvertFrom-Json
foreach ($field in 'computerName','userSid','dsdt','ssdt','qci2c','qcGPI','ucm','rt54') {
    if ($targetPolicy.$field -isnot [string] -or [string]::IsNullOrWhiteSpace($targetPolicy.$field)) {
        throw "Missing local setting $field"
    }
    if ($field -notin 'computerName','userSid' -and $targetPolicy.$field -notmatch '\A[0-9a-fA-F]{64}\z') {
        throw "Invalid SHA-256 in $field"
    }
}
$who = [Security.Principal.WindowsIdentity]::GetCurrent()
if ($env:COMPUTERNAME -ne $targetPolicy.computerName -or $who.User.Value -ne $targetPolicy.userSid -or
    -not ([Security.Principal.WindowsPrincipal]::new($who)).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'Phone or admin mismatch'
}
