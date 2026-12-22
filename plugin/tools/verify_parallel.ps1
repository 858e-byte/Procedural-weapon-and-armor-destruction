# Procedural Armor Destruction (0.34.0) - the checks of verify_release.ps1 -Quick, its independent parts at the same time (the same checks,
# none left out). The whole run (without -Quick) stays one after the other: its parts are heavy in memory.
#   verify_parallel.ps1 [folder of the reports]
param([string]$Out = (Join-Path (Split-Path $PSScriptRoot -Parent) 'work\verify_quick'))
New-Item -ItemType Directory -Force $Out | Out-Null
$t0 = Get-Date
$runs = foreach ($part in 'build', 'desk', 'lab', 'mesh', 'body', 'text') {
    $p = Start-Process powershell.exe -PassThru -WindowStyle Hidden -RedirectStandardOutput "$Out\part_$part.txt" -RedirectStandardError "$Out\part_$part.err" `
        -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSScriptRoot\verify_release.ps1`"", '-Quick', '-Part', $part
    $null = $p.Handle  # or its exit code is lost
    [pscustomobject]@{ part = $part; p = $p }
}
$bad = @()
foreach ($r in $runs) {
    $r.p.WaitForExit()
    $verdict = @(Select-String -Path "$Out\part_$($r.part).txt" -Pattern 'VERDICT' | ForEach-Object Line) -join ' '
    '{0,-6} {1,5:n0} s  {2}' -f $r.part, ($r.p.ExitTime - $r.p.StartTime).TotalSeconds, $verdict
    if ($r.p.ExitCode -ne 0 -or $verdict -notmatch 'VERDICT: OK') { $bad += $r.part; Get-Content "$Out\part_$($r.part).err" -TotalCount 15 }
}
'{0:n0} s in all' -f ((Get-Date) - $t0).TotalSeconds
if ($bad) { "VERDICT: NOT OK - $($bad -join ', ')"; exit 1 }
'VERDICT: OK (quick, every part)'
