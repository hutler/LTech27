param([Parameter(Mandatory=$true)][string]$Tool)
$ErrorActionPreference='Stop'
$scratch=Join-Path ([IO.Path]::GetTempPath()) ('LTech-Automation-'+[guid]::NewGuid())
$project=Join-Path $scratch 'Workshop.ltproject'
$maps=Join-Path $scratch 'Content/Maps'
$asset=[guid]::NewGuid().ToString()
$segment=[guid]::NewGuid().ToString()
$instance=[guid]::NewGuid().ToString()
$utf8=New-Object System.Text.UTF8Encoding($false)
function Save-Json($path,$value) {
    [IO.File]::WriteAllText($path,($value | ConvertTo-Json -Depth 10),$utf8)
}
function Check-Report($report) {
    $ref=$report.references[0]
    if ($report.references.Count -ne 1 -or $ref.assetId -ne $asset -or $ref.instanceId -ne $instance -or
        $ref.sublevel -ne 'West' -or $ref.map -ne 'Content/Maps/Room.ltmap' -or $report.unreadableMaps.Count -ne 0) {
        throw 'Unexpected prefab reference report'
    }
}
try {
    [void][IO.Directory]::CreateDirectory($maps)
    Save-Json $project @{format='ltech.project';version=1;id=[guid]::NewGuid().ToString()}
    $record=@{}; $record[$instance]=@{type='PrefabInstance';name='Lamp';assetId=$asset;position=@(1,2,3)}
    Save-Json (Join-Path $maps 'West.ltsegment') @{format='ltech.segment';version=1;id=$segment;records=$record}
    Save-Json (Join-Path $maps 'Room.ltmap') @{format='ltech.world';version=1;id=[guid]::NewGuid().ToString();
        startup=$segment;segments=@(@{id=$segment;name='West';file='West.ltsegment'})}
    $example=Join-Path (Split-Path -Parent $Tool) 'prefab_references.das'
    $result=@(& $Tool --script $project $example $asset)
    if ($LASTEXITCODE -ne 0) {throw 'daScript execution failed'}
    Check-Report ($result[-1] | ConvertFrom-Json)
    $messages=@(
        @{id=1;method='initialize';params=@{protocolVersion='2025-11-25';capabilities=@{};clientInfo=@{name='Studio test';version='1'}}}
        @{method='notifications/initialized'}
        @{id=2;method='tools/list'}
        @{id=3;method='tools/call';params=@{name='prefab_references';arguments=@{assetId=$asset}}}
        @{id=4;method='tools/call';params=@{name='prefab_references';arguments=@{assetId='invalid'}}}
        @{id=5;method='ping'}
    )
    $lines=foreach($message in $messages) {$message.jsonrpc='2.0'; $message | ConvertTo-Json -Depth 9 -Compress}
    $answers=@($lines | & $Tool --mcp $project | ForEach-Object {$_ | ConvertFrom-Json})
    if ($LASTEXITCODE -ne 0 -or $answers.Count -ne 5 -or $answers[0].result.protocolVersion -ne '2025-11-25' -or
        $answers[1].result.tools[0].name -ne 'prefab_references' -or !$answers[3].result.isError -or $answers[4].id -ne 5) {
        throw 'MCP handshake, discovery or error recovery failed'
    }
    Check-Report $answers[2].result.structuredContent
    Check-Report ($answers[2].result.content[0].text | ConvertFrom-Json)
} finally {
    if ((Split-Path -Parent $scratch) -eq [IO.Path]::GetTempPath().TrimEnd('\') -and (Test-Path -LiteralPath $scratch)) {
        Remove-Item -LiteralPath $scratch -Recurse -Force
    }
}
