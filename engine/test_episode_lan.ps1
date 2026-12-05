param([Parameter(Mandatory)][string]$Package,[Parameter(Mandatory)][string]$Reports,
      [ValidatePattern('^(start|e1m[1-8])$')][string]$Map='e1m4', [switch]$Impacts)
$ErrorActionPreference = 'Stop'
if ($Impacts) { $Map = 'e1m1' }
$packagePath = (Resolve-Path -LiteralPath $Package).Path
$run = (New-Item -ItemType Directory -Force (Join-Path $Reports ([guid]::NewGuid().ToString('N')))).FullName
$serverExe = Join-Path $packagePath 'quake_server.exe'
$clientExe = Join-Path $packagePath 'quake_client.exe'
$portFile = Join-Path $run 'port'
$stopFile = Join-Path $run 'stop'
$children = @()
try {
    $start = New-Object Diagnostics.ProcessStartInfo
    $start.FileName = $serverExe
    $start.WorkingDirectory = $run
    $start.Arguments = '--map ' + $Map + ' --listen 127.0.0.1:0 --port-file "' + $portFile + '" --stop-file "' + $stopFile + '"'
    if ($Impacts) { $start.Arguments += ' --impact-range' }
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $server = [Diagnostics.Process]::Start($start)
    $children += $server
    $deadline = (Get-Date).AddSeconds(25)
    while (!(Test-Path -LiteralPath $portFile)) {
        if ($server.HasExited -or (Get-Date) -gt $deadline) { throw 'Server failed to bind' }
        Start-Sleep -Milliseconds 80
    }
    $address = '127.0.0.1:' + (Get-Content -LiteralPath $portFile)
    $check = if ($Impacts) { '--check-impacts' } else { '--check' }
    foreach ($role in 'first','second') {
        $work = (New-Item -ItemType Directory (Join-Path $run $role)).FullName
        $p = Start-Process -FilePath $clientExe -ArgumentList @('--connect',$address,$check,('"' + $work + '"')) -WorkingDirectory $work -PassThru -WindowStyle Hidden
        $null = $p.Handle
        $children += $p
    }
    foreach ($p in $children[1..2]) {
        if (!$p.WaitForExit(100000) -or $p.ExitCode -ne 0) { throw "Episode client failed. Reports $run" }
    }
    foreach ($role in 'first','second') {
        $report=Get-Content -LiteralPath (Join-Path $run "$role/play.txt")
        if ($Impacts) {
            $lines = @(Get-Content -LiteralPath (Join-Path $run "$role/impacts.txt"))
            if ($report -notmatch 'events=(\d+)' -or [int]$Matches[1] -ne $lines.Count) {
                throw "Repeated or missing impact presentation: $report"
            }
            Write-Output $report
            continue
        }
        if ($report -notmatch "^map=$Map .*gunMask=15 .*peer=1") { throw "Unexpected client result $report" }
        if ($Map -eq 'e1m1' -and $report -notmatch 'remoteSteps=[1-9]\d* remoteStepAudio=1') {
            throw "Remote footsteps were not played: $report"
        }
        Write-Output $report
    }
    if ($Impacts) {
        $first = [System.Collections.Generic.HashSet[string]]::new([string[]](Get-Content (Join-Path $run 'first/impacts.txt')))
        $first.IntersectWith([string[]](Get-Content (Join-Path $run 'second/impacts.txt')))
        foreach ($player in 1,2) { foreach ($weapon in 0,1) { foreach ($surface in 1,2,4) {
            if (!($first -match "^\d+ $player $weapon $surface ")) {
                throw "Clients disagree on the point of impact for player $player weapon $weapon surface $surface"
            }
        } } }
        Write-Output "Identical impact IDs, materials and positions on both clients: $($first.Count)"
    }
    Set-Content -LiteralPath $stopFile -Value stop
    if (!$server.WaitForExit(5000) -or $server.ExitCode -ne 0) { throw 'Headless server did not stop cleanly' }
    Write-Output "Reports $run"
} finally {
    foreach ($p in $children) { if (!$p.HasExited) { $p.Kill(); $p.WaitForExit() } }
}
