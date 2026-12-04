param([string]$Server, [string]$Client, [string]$Scratch, [switch]$Arena)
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
    foreach ($role in $roles) {
        $processes += Start-Participant $Client $role @($mode,$address,$role,$run)
    }
    $deadline = (Get-Date).AddSeconds(100)
    foreach ($p in $processes[1..($roles.Count)]) {
        while (!$p.HasExited) {
            if ($serverProcess.HasExited -or (Get-Date) -gt $deadline) { throw "LAN test timeout or server exit. $run" }
            Start-Sleep -Milliseconds 100
        }
        if ($p.ExitCode -ne 0) { throw "Client exited with code $($p.ExitCode). $run" }
    }
    $a=Get-Content (Join-Path $run 'a.passed')
    $b=Get-Content (Join-Path $run 'b.passed')
    if (!$Arena) { $late=Get-Content (Join-Path $run 'late.passed') }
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
            if ($traces.a[$tick] -ne $traces.b[$tick] -or (!$Arena -and $traces.a[$tick] -ne $traces.late[$tick])) {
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
    Write-Output $a,$b,$late,$log
} finally {
    foreach ($p in $processes) { if (!$p.HasExited) { $p.Kill(); $p.WaitForExit() } }
    if ($hostOutput) { [IO.File]::WriteAllText((Join-Path $hostWork 'out.txt'), $hostOutput.Result) }
    if ($hostError)  { [IO.File]::WriteAllText((Join-Path $hostWork 'error.txt'), $hostError.Result); Write-Output $hostError.Result }
    Write-Output "Reports: $run"
}
