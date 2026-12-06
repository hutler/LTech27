param([Parameter(Mandatory)][string]$Bin,[Parameter(Mandatory)][string]$Reports,[switch]$Enemy,[switch]$Stream)
$ErrorActionPreference='Stop'
$binPath=(Resolve-Path -LiteralPath $Bin).Path
$run=(New-Item -ItemType Directory -Force (Join-Path $Reports ([guid]::NewGuid().ToString('N')))).FullName
$children=@()
try {
    $settings=New-Object Diagnostics.ProcessStartInfo
    $settings.FileName="$binPath/ltech_server.exe"
    $settings.WorkingDirectory=$run
    $settings.Arguments='--gameplay-room --check-headless --sync-gameplay-uses --listen 127.0.0.1:0 --port-file port --stop-file stop'
    if ($Stream) { $settings.Arguments='--brush-room --check-headless --check-stream-collision --impaired --listen 127.0.0.1:0 --port-file port --stop-file stop' }
    $settings.UseShellExecute=$false
    $settings.CreateNoWindow=$true
    $settings.RedirectStandardOutput=$true
    $settings.RedirectStandardError=$true
    $hostProcess=[Diagnostics.Process]::Start($settings)
    $out=$hostProcess.StandardOutput.ReadToEndAsync()
    $err=$hostProcess.StandardError.ReadToEndAsync()
    $children+=$hostProcess
    $until=(Get-Date).AddSeconds(30)
    while (!(Test-Path "$run/port")) {
        if ($hostProcess.HasExited -or (Get-Date) -gt $until) {throw "Server failed to bind. Reports $run"}
        Start-Sleep -Milliseconds 80
    }
    $address='127.0.0.1:'+(Get-Content "$run/port")
    $clientMode=if ($Enemy) {'--verify-enemy-room'} else {'--verify-gameplay-room'}
    $roles=if ($Stream) {@('walker','observer')} else {@('first','second')}
    foreach ($role in $roles) {
        $work=(New-Item -ItemType Directory -Path "$run/$role").FullName
        $clientArgs=if ($Stream) {@('--verify-stream',$address,$role,('"'+$work+'"'))} else {@($clientMode,$address,('"'+$work+'"'))}
        $child=Start-Process -FilePath "$binPath/ltech_client.exe" -WindowStyle Hidden -WorkingDirectory $work -PassThru -ArgumentList $clientArgs
        $null=$child.Handle
        $children+=$child
    }
    $until=(Get-Date).AddSeconds(55)
    foreach ($p in $children[1..2]) {
        while (!$p.WaitForExit(100)) {
            if ($hostProcess.HasExited -or (Get-Date) -gt $until) {throw "Room playthrough timed out. Reports $run"}
        }
        if ($p.ExitCode -ne 0) {throw "Client failed. Reports $run"}
    }
    Set-Content "$run/stop" stop
    if (!$hostProcess.WaitForExit(5000) -or $hostProcess.ExitCode -ne 0) {throw "Server failed. Reports $run"}
    [IO.File]::WriteAllText("$run/server.log",$out.Result)
    if ($Stream) {
        $a=Get-Content -Raw "$run/walker/result.json" | ConvertFrom-Json
        $b=Get-Content -Raw "$run/observer/result.json" | ConvertFrom-Json
        $enters=@(Select-String -Path "$run/server.log" -Pattern '^stream enter player=(\d+) trigger=(\S+) target=West tick=(\d+)' | ForEach-Object {$_.Matches[0]})
        $collider=Select-String -Path "$run/server.log" -Pattern '^stream collision miss-before hit-after guid=(\S+) y=2.250 tick=(\d+)'
        if ($a.player -eq $b.player -or $enters.Count -ne 1 -or [int]$enters[0].Groups[1].Value -ne $a.player -or !$collider -or
            $a.guid -ne $b.guid -or $collider.Matches[0].Groups[1].Value -ne $a.guid -or
            [int]$enters[0].Groups[3].Value -ge [int]$collider.Matches[0].Groups[2].Value -or
            $a.tick -lt [int]$collider.Matches[0].Groups[2].Value -or $b.tick -lt [int]$collider.Matches[0].Groups[2].Value -or
            ($a.west | ConvertTo-Json -Compress) -ne ($b.west | ConvertTo-Json -Compress) -or
            $b.eye[2] -gt -4.25 -or !(Test-Path "$run/walker/west.png") -or !(Test-Path "$run/observer/west.png")) {
            throw "Inconsistent streamed world. Reports $run"
        }
        Write-Output "PASS player $($a.player) entered, observer $($b.player) stayed outside; both rendered $($a.guid). Jolt hit y=2.250. Reports $run"
        return
    }
    $a=Get-Content -Raw "$run/first/result.json" | ConvertFrom-Json
    $b=Get-Content -Raw "$run/second/result.json" | ConvertFrom-Json
    if ($Enemy) {
        $authoritative=@{}
        foreach ($line in (Get-Content "$run/server.log")) {
            if ($line.StartsWith('actor ')) {
                $sample=$line.Substring(6) | ConvertFrom-Json
                $authoritative[[int]$sample.tick]=$sample
            }
        }
        if ($a.player -eq $b.player -or $a.winner -eq $b.winner -or ($a.shot -join ',') -ne ($b.shot -join ',') -or
            $a.shot[0] -ne 2 -or $a.ogre -ne $b.ogre -or $a.deathTick -ne $b.deathTick -or !$a.deathPose -or !$b.deathPose -or
            $a.victim -ne $b.victim -or $a.strikes -ne $b.strikes -or $a.strikes -lt 1) {throw "Clients disagree about encounter. Reports $run"}
        $common=@{}
        foreach ($client in @($a,$b)) {
            $expectedHp=if ($client.player -eq $a.victim) {100-14*$a.strikes} else {100}
            if ($client.hp -ne $expectedHp) {throw "Wrong player took melee damage. Reports $run"}
            foreach ($s in $client.samples) {
                $server=$authoritative[[int]$s.tick]
                if (!$server -or $server.guid -ne $a.ogre -or $s.hp -ne $server.hp) {throw "Unknown authoritative pose at $($s.tick)"}
                foreach ($k in 'target','mode','since','strikes','victim','strikeTick') {
                    if ($s.state.$k -ne $server.state.$k) {throw "State mismatch for $k at $($s.tick)"}
                }
                for ($i=0;$i -lt 3;$i++) {
                    if ([math]::Abs($s.pos[$i]-$server.pos[$i]) -gt .001) {throw "Position mismatch at $($s.tick)"}
                }
                if ($s.state.mode -eq 1 -and $s.state.target -eq $a.victim) { $common[[int]$s.tick]++ }
                if ($s.state.mode -eq 4 -and ($s.state.target -ne 0 -or $s.state.strikes -ne $a.strikes)) {throw 'The dead enemy acted'}
            }
        }
        $ticks=@($common.Keys | Where-Object {$common[$_] -eq 2} | Sort-Object)
        if ($ticks.Count -lt 2) {throw "No common samples of pursuit. Reports $run"}
        $from=$authoritative[$ticks[0]].pos
        $to=$authoritative[$ticks[-1]].pos
        $travel=[math]::Sqrt([math]::Pow($to[0]-$from[0],2)+[math]::Pow($to[2]-$from[2],2))
        if ($travel -lt .8) {throw "Insufficient visible pursuit: $travel m. Reports $run"}
        Write-Output ("PASS two clients observed target {0}, pursuit {1:F2} m ({2} shared ticks), {3} hits, death tick {4}. Reports {5}" -f $a.victim,$travel,$ticks.Count,$a.strikes,$a.deathTick,$run)
        return
    }
    if ($a.player -eq $b.player -or $a.winner -eq $b.winner -or ($a.shot -join ',') -ne ($b.shot -join ',') -or
        $a.ogre -ne $b.ogre -or $a.hpBefore -ne $b.hpBefore -or $a.hpAfter -ne $b.hpAfter -or $a.hpAfter -ge $a.hpBefore -or
        !($a.pickupHidden -and $b.pickupHidden -and $a.ogreRendered -and $b.ogreRendered)) {throw "Clients disagree. Reports $run"}
    $uses=@(Select-String -Path "$run/server.log" -Pattern '^use tick=(\d+) player=(\d+) target=(\S+) accepted=([01])' | ForEach-Object {$_.Matches[0]})
    if ($uses.Count -ne 2 -or $uses[0].Groups[1].Value -ne $uses[1].Groups[1].Value -or
        $uses[0].Groups[2].Value -eq $uses[1].Groups[2].Value -or $uses[0].Groups[3].Value -ne $uses[1].Groups[3].Value -or
        $uses[0].Groups[4].Value -eq $uses[1].Groups[4].Value -or
        @($uses | Where-Object {$_.Groups[4].Value -eq '1' -and [int]$_.Groups[2].Value -eq $a.shot[1]}).Count -ne 1) { throw "Expected one grant on simultaneous requests. Reports $run" }
    $shots=@(Select-String -Path "$run/server.log" -Pattern '^shot serial=(\d+) player=(\d+) target=(\S+) damage=(\d+) hp=(\d+)' | ForEach-Object {$_.Matches[0]})
    if ($shots.Count -ne 1 -or $shots[0].Groups[1].Value -ne '1' -or
        [int]$shots[0].Groups[2].Value -ne $a.shot[1] -or $shots[0].Groups[3].Value -ne $a.ogre -or
        [int]$shots[0].Groups[4].Value -ne $a.shot[3] -or [int]$shots[0].Groups[5].Value -ne $a.hpAfter) {throw "Server and clients disagree on hit. Reports $run"}
    Write-Output "PASS two clients, pickup tick $($uses[0].Groups[1].Value), shooter $($a.shot[1]), ogre HP $($a.hpBefore) -> $($a.hpAfter). Reports $run"
} finally {
    foreach ($p in $children) {if (!$p.HasExited) {$p.Kill(); $p.WaitForExit()}}
    if ($out) {[IO.File]::WriteAllText("$run/server.log",$out.Result)}
    if ($err) {[IO.File]::WriteAllText("$run/server.err",$err.Result)}
}

