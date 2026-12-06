param([Parameter(Mandatory)][string]$Package,[Parameter(Mandatory)][string]$Reports,
      [ValidatePattern('^(start|e1m[1-8])$')][string]$Map='e1m4', [switch]$Impacts,
      [ValidatePattern('^[a-zA-Z0-9_-]+$')][string]$PickupRace,
      [ValidateRange(0,3)][int]$AmmoSlot=1, [ValidateRange(1,250)][int]$Amount=18,
      [string]$Content)
$ErrorActionPreference = 'Stop'
if ($Impacts -and $PickupRace) {throw 'Choose one test mode'}
if ($Impacts -or $PickupRace) { $Map = 'e1m1' }
if ($Content) { $Content = (Resolve-Path -LiteralPath $Content).Path }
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
    if ($Content) { $start.Arguments += ' --content "' + $Content + '"' }
    if ($PickupRace) { $start.Arguments += ' --race-pickup ' + $PickupRace + ' --race-dir "' + $run + '"' }
    if ($Impacts) { $start.Arguments += ' --impact-range' }
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardError = $true
    $server = [Diagnostics.Process]::Start($start)
    $stderr = $server.StandardError.ReadToEndAsync()
    $children += $server
    $deadline = (Get-Date).AddSeconds(25)
    while (!(Test-Path -LiteralPath $portFile)) {
        if ($server.HasExited -or (Get-Date) -gt $deadline) { throw 'Server failed to bind' }
        Start-Sleep -Milliseconds 80
    }
    $address = '127.0.0.1:' + (Get-Content -LiteralPath $portFile)
    $check = if ($PickupRace) { '--check-pickup' } elseif ($Impacts) { '--check-impacts' } else { '--check' }
    foreach ($role in 'first','second') {
        $work = (New-Item -ItemType Directory (Join-Path $run $role)).FullName
        $argsForClient = @('--connect',$address,$check,('"' + $work + '"'))
        if ($Content) { $argsForClient += @('--content',('"' + $Content + '"')) }
        if ($PickupRace) { $argsForClient += @('--race-pickup',$PickupRace) }
        $p = Start-Process -FilePath $clientExe -ArgumentList $argsForClient -WorkingDirectory $work -PassThru -WindowStyle Hidden
        $null = $p.Handle
        $children += $p
    }
    if ($PickupRace) {
        $deadline = (Get-Date).AddSeconds(65)
        while (!(Test-Path -LiteralPath "$run/first/ready") -or !(Test-Path -LiteralPath "$run/second/ready")) {
            if ($server.HasExited -or $children[1].HasExited -or $children[2].HasExited -or (Get-Date) -gt $deadline) {
                throw "Clients failed to render live pickup. Reports $run"
            }
            Start-Sleep -Milliseconds 80
        }
        Set-Content -LiteralPath "$run/start" -Value go
    }
    foreach ($p in $children[1..2]) {
        $deadline = (Get-Date).AddSeconds(100)
        while (!$p.WaitForExit(100)) {
            if ($server.HasExited) { throw "Server stopped: $($stderr.Result). Reports $run" }
            if ((Get-Date) -gt $deadline) { throw "Episode client timed out. Reports $run" }
        }
        if ($p.ExitCode -ne 0) { throw "Episode client failed. Reports $run" }
    }
    if ($PickupRace) {
        $authority = Get-Content -Raw -LiteralPath "$run/server.json" | ConvertFrom-Json
        $ids = @{}
        $total = 0
        if ($authority.key -ne $PickupRace -or $authority.overlaps -ne 2 -or $authority.tick -le $authority.start) {
            throw "Server failed to establish simultaneous overlap: $run"
        }
        foreach ($role in 'first','second') {
            $view = Get-Content -Raw -LiteralPath "$run/$role/pickup.json" | ConvertFrom-Json
            $id = [int]$view.player
            if ($id -notin 1,2 -or $ids.ContainsKey($id) -or $view.key -ne $PickupRace -or
                $view.index -ne $authority.index -or $view.rendered -or $view.firstHidden -lt $authority.tick) {
                throw "Inconsistent peer or pickup identity: $run"
            }
            $ids[$id] = $true
            for ($slot=0; $slot -lt 4; ++$slot) {
                $delta = $view.after[$slot] - $view.before[$slot]
                if ($view.before[$slot] -ne $authority.before[$id-1][$slot] -or $view.after[$slot] -ne $authority.after[$id-1][$slot] -or
                    ($delta -ne 0 -and ($slot -ne $AmmoSlot -or $delta -ne $Amount))) {throw "Incorrect inventory on player $id"}
                $total += $delta
            }
            Write-Output "Player $id ammo $($view.before[$AmmoSlot]) -> $($view.after[$AmmoSlot]), mesh hidden through tick $($view.heldThrough)"
        }
        if ($total -ne $Amount) { throw "Expected $Amount total rounds, saw $total" }
        Write-Output "Two overlaps on server tick $($authority.tick), one grant; reports $run"
    }
    foreach ($role in 'first','second') {
        if ($PickupRace) {continue}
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
    if ($stderr) { [IO.File]::WriteAllText((Join-Path $run 'server.log'),$stderr.Result) }
}
