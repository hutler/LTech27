param([string]$Server, [string]$Client, [string]$Scratch, [switch]$Arena, [switch]$Reload, [string]$Checkpoint)
$ErrorActionPreference = 'Stop'
$run = Join-Path $Scratch ([Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force $run | Out-Null
$portFile = Join-Path $run 'port'
$stopFile = Join-Path $run 'stop'
$processes = @()
function Start-Participant($exe, $role, [string[]]$arguments) {
    $work = Join-Path $run $role
    New-Item -ItemType Directory $work | Out-Null
    $quoted = @($arguments | ForEach-Object { '"' + $_ + '"' })
    $child = Start-Process -FilePath $exe -ArgumentList $quoted -PassThru -WorkingDirectory $work -WindowStyle Hidden -RedirectStandardOutput (Join-Path $work 'out.txt') -RedirectStandardError (Join-Path $work 'error.txt')
    $null = $child.Handle
    return $child
}
try {
    $hostWork = (New-Item -ItemType Directory (Join-Path $run 'host')).FullName
    $start = New-Object System.Diagnostics.ProcessStartInfo
    $start.FileName = $Server
    $start.WorkingDirectory = $hostWork
    $start.Arguments = '--listen 127.0.0.1:0 --impaired --check-headless --port-file "' + $portFile + '" --stop-file "' + $stopFile + '"'
    if ($Arena) { $start.Arguments += ' --arena' }
    if ($Checkpoint) {
        $Reload = $true
        $saved = Join-Path $run 'checkpoint.json'
        Copy-Item -LiteralPath $Checkpoint -Destination $saved
        $start.Arguments += ' --load-room-save "' + $saved + '"'
    }
    if ($Reload) {
        $entry = Join-Path $run 'objects.das'
        $scripts = Join-Path (Split-Path $Server) 'scripts'
        Copy-Item -LiteralPath (Join-Path $scripts 'objects.das') -Destination $entry
        $classDir = New-Item -ItemType Directory -Path (Join-Path $run 'classes')
        $scriptPath = Join-Path $classDir.FullName 'sliding_door.das'
        $original = [IO.File]::ReadAllText((Join-Path $scripts 'gameplay/classes/sliding_door.das'))
        # Hold phase 48 while both graphical clients sample the checkpoint.
        $staged = $original.Replace('let delta=goal-offset', 'if (offset.x == 48.0 && speed_scale == 1.0) { return float4(offset,0.) }
    let delta=goal-offset')
        $faster = $staged.Replace('let speed_scale = 1.0', 'let speed_scale = 2.5')
        if ($original -eq $staged -or $faster -eq $staged) { throw 'Door test fixture no longer matches script' }
        [IO.File]::WriteAllText($scriptPath, $staged)
        $start.Arguments += ' --check-door-bounds --room-script "' + $entry + '"'
    }
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $serverProcess = [System.Diagnostics.Process]::Start($start)
    $hostOutput = $serverProcess.StandardOutput.ReadToEndAsync()
    $hostError = $serverProcess.StandardError.ReadToEndAsync()
    $processes += $serverProcess
    $deadline = (Get-Date).AddSeconds(12)
    while (!(Test-Path $portFile)) {
        if ($serverProcess.HasExited -or (Get-Date) -gt $deadline) { throw 'Dedicated host failed to bind' }
        Start-Sleep -Milliseconds 50
    }
    $address = '127.0.0.1:' + (Get-Content $portFile)
    $roles=@('a','b','late'); $mode='--verify-lan'; $extension='.patrol'
    if ($Arena) { $roles=@('a','b'); $mode='--verify-arena'; $extension='.arena' }
    if ($Reload) { $roles=@('a','b') }
    foreach ($role in $roles) {
        $processes += Start-Participant $Client $role @($mode,$address,$role,$run)
    }
    $deadline = (Get-Date).AddSeconds(100)
    if ($Reload) {
        while (!(Test-Path (Join-Path $run 'a.forty')) -or !(Test-Path (Join-Path $run 'b.forty'))) {
            if ($serverProcess.HasExited -or ($processes | Where-Object HasExited) -or (Get-Date) -gt $deadline) {
                throw "Clients missed the 40% checkpoint. $run"
            }
            Start-Sleep -Milliseconds 50
        }
        $temp = $scriptPath + '.tmp'
        # First reject an ABI change, then replace only the speed in the working version.
        [IO.File]::WriteAllText($temp, $staged.Replace('flags,keys,depth : int;', 'flags,keys,depth : uint;'))
        [IO.File]::Replace($temp, $scriptPath, ($scriptPath + '.previous'))
        Start-Sleep -Milliseconds 500
        [IO.File]::WriteAllText($temp, $faster)
        [IO.File]::Replace($temp, $scriptPath, ($scriptPath + '.rejected'))
    }
    foreach ($p in $processes[1..($roles.Count)]) {
        while (!$p.HasExited) {
            if ($serverProcess.HasExited -or (Get-Date) -gt $deadline) { throw "LAN test timeout or server exit. $run" }
            Start-Sleep -Milliseconds 100
        }
        if ($p.ExitCode -ne 0) { throw "Client exited with code $($p.ExitCode). $run" }
    }
    $a=Get-Content (Join-Path $run 'a.passed')
    $b=Get-Content (Join-Path $run 'b.passed')
    if (!$Arena -and !$Reload) { $late=Get-Content (Join-Path $run 'late.passed') }
    $traces = @{}
    foreach ($role in $roles) {
        $trace = @{}
        foreach ($row in Get-Content (Join-Path $run ($role+$extension))) {
            $tick, $state = $row -split ' ',2
            $trace[$tick] = $state
        }
        $traces[$role] = $trace
    }
    $common = 0
    foreach ($tick in $traces[$roles[-1]].Keys) {
        if ($traces.a.ContainsKey($tick) -and $traces.b.ContainsKey($tick)) {
            if ($traces.a[$tick] -ne $traces.b[$tick] -or (!$Arena -and !$Reload -and $traces.a[$tick] -ne $traces.late[$tick])) {
                throw "NPC differs between clients on server tick $tick"
            }
            ++$common
        }
    }
    if ($common -lt 2) { throw 'Too few common server ticks to compare the late join' }
    Write-Output "Identical NPC state on $common shared server ticks"
    if (!$Arena -and @(@($a,$b) | Where-Object { $_ -match 'batteries=1' }).Count -ne 1) { throw 'Expected a single winner' }
    Set-Content -LiteralPath $stopFile -Value 'stop'
    if (!$serverProcess.WaitForExit(5000) -or $serverProcess.ExitCode -ne 0) { throw 'Dedicated host failed to stop' }
    $log=$hostOutput.Result
    if ($log -notmatch 'dropped=[1-9]\d* duplicated=[1-9]\d* reordered=[1-9]\d*') { throw 'Transport impairments were not exercised' }
    if ($Reload) {
        if ($hostError.Result -notmatch 'Room script reload rejected' -or
            $log -notmatch 'Door edge rays passed: checkpoint=[1-9]\d* ticks, moving=[1-9]\d* ticks') {
            throw 'Missing ABI rejection or collision evidence'
        }
        $doorTraces = @{}
        foreach ($role in $roles) {
            $observed = @{}
            $previous = 0.0
            $previousTick = 0
            $held = $false
            $fasterIntervals = 0
            foreach ($line in Get-Content (Join-Path $run ($role + '.door'))) {
                $t,$step = $line -split ' '
                $n = [int]$t
                $phase = [double]::Parse($step, [Globalization.CultureInfo]::InvariantCulture)
                if ($phase -lt $previous) { throw "$role saw the door reset" }
                if ($previous -eq 48 -and $phase -eq 48) { $held = $true }
                if ($phase -gt 48 -and $phase -lt 120) {
                    if (($phase - 48) % 2.5 -ne 0) { throw "$role saw a discontinuity after reload" }
                    if ($previous -gt 48) {
                        if (($phase - $previous) -ne 2.5 * ($n - $previousTick)) { throw "$role saw wrong door speed" }
                        ++$fasterIntervals
                    } elseif ($phase - 48 -gt 2.5 * ($n - $previousTick)) { throw "$role saw a jump on reload" }
                }
                $observed[$n]=$phase
                $previous = $phase
                $previousTick = $n
            }
            if (!$held -or $fasterIntervals -lt 2 -or $previous -ne 120) { throw "$role missed reload progression" }
            $doorTraces[$role]=$observed
            Write-Output "$role saw 48/120, then 2.5 units/tick over $fasterIntervals intervals, then 120/120"
        }
        foreach ($tick in $doorTraces.a.Keys) {
            if ($doorTraces.b.ContainsKey($tick) -and $doorTraces.a[$tick] -ne $doorTraces.b[$tick]) {
                throw "Replicated door differs at tick $tick"
            }
        }
    }
    Write-Output $a,$b,$late,$log
} finally {
    foreach ($p in $processes) { if (!$p.HasExited) { $p.Kill(); $p.WaitForExit() } }
    if ($hostOutput) { [IO.File]::WriteAllText((Join-Path $hostWork 'out.txt'), $hostOutput.Result) }
    if ($hostError)  { [IO.File]::WriteAllText((Join-Path $hostWork 'error.txt'), $hostError.Result); Write-Output $hostError.Result }
    Write-Output "Reports: $run"
}
