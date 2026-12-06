param(
    [string]$Pak,
    [string]$BuildDirectory,
    [string]$PackageDirectory
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$libre = !$Pak
if ($libre) { $Pak = Join-Path $root 'game/librequake/demo.pak' }
$pakPath = (Resolve-Path -LiteralPath $Pak).Path
if ($pakPath -eq (Join-Path $root 'game/librequake/demo.pak')) { $libre = $true }
if (!$BuildDirectory) {$BuildDirectory = Join-Path $root 'build/wicked-release'}
if (!$PackageDirectory) {
    $folder = if ($libre) { 'build/QuakeEpisode1-Win64' } else { 'build/LegacyEpisode-Win64' }
    $PackageDirectory = Join-Path $root $folder
}
$buildPath = [IO.Path]::GetFullPath($BuildDirectory)
$packagePath = [IO.Path]::GetFullPath($PackageDirectory)
$cmake = Get-Command cmake -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source -First 1
if (!$cmake) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    $cmake = & $vswhere -latest -products '*' -find 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' | Select-Object -First 1
}
if (!$cmake) {throw 'CMake 3.26+ is required'}
function Run([string]$program, [string[]]$arguments) {
    & $program @arguments
    if ($LASTEXITCODE -ne 0) {throw "$program exited with $LASTEXITCODE"}
}
Run $cmake @('-S',(Join-Path $root 'engine'),'-B',$buildPath,'-G','Visual Studio 17 2022','-A','x64')
Run $cmake @('--build',$buildPath,'--config','Release','--target','ltech_editor','quake_cook','quake_client','quake_server','--parallel','3')
$bin = Join-Path $buildPath 'bin/Release'
$null = New-Item -ItemType Directory -Force $packagePath
$stage = (New-Item -ItemType Directory (Join-Path $packagePath ('.cook-'+[guid]::NewGuid().ToString('N')))).FullName
$content = Join-Path $stage 'content'
$profile = if ($libre) { @('--librequake') } else { @() }
Run (Join-Path $bin 'quake_cook.exe') (@($pakPath,$content)+$profile)
Run 'node' (@((Join-Path $PSScriptRoot 'quake_assets/prepare-episode.mjs'),$pakPath,(Join-Path $bin 'Editor.exe'),$content)+$profile)
Run (Join-Path $bin 'quake_server.exe') @('--verify','--content',$content)
foreach ($file in 'quake_client.exe','quake_server.exe','dxcompiler.dll','libDaScriptDyn.dll','libDaScriptDyn_runtime.dll') {
    Copy-Item -LiteralPath (Join-Path $bin $file) -Destination (Join-Path $packagePath $file)
}
Run $cmake @('--install',$buildPath,'--config','Release','--component','EpisodeRuntime','--prefix',$packagePath)
foreach ($file in 'msvcp140.dll','vcruntime140.dll','vcruntime140_1.dll') {
    if (!(Test-Path -LiteralPath (Join-Path $packagePath $file) -PathType Leaf)) { throw "Missing x64 runtime library: $file" }
}
Run $cmake @('-E','copy_directory_if_different',(Join-Path $bin 'shaders'),(Join-Path $packagePath 'shaders'))
if (Test-Path -LiteralPath (Join-Path $bin 'shadercache')) {
    Run $cmake @('-E','copy_directory_if_different',(Join-Path $bin 'shadercache'),(Join-Path $packagePath 'shadercache'))
}
Run $cmake @('-E','copy_directory_if_different',(Join-Path $bin 'daslib'),(Join-Path $stage 'daslib'))
Run $cmake @('-E','copy_directory_if_different',(Join-Path $root 'game/librequake/scripts'),(Join-Path $stage 'scripts/librequake'))
Run $cmake @('-E','copy_directory_if_different',(Join-Path $root 'game/gameplay'),(Join-Path $stage 'scripts/gameplay'))
Run $cmake @('-E','copy_directory_if_different',(Join-Path $root 'game/librequake/gameplay'),(Join-Path $stage 'scripts/gameplay/classes'))
$licenses = (New-Item -ItemType Directory -Force (Join-Path $stage 'licenses')).FullName
Copy-Item -LiteralPath (Join-Path $bin 'licenses/daslang') -Destination (Join-Path $licenses 'daslang') -Recurse
$license = Join-Path $root 'LICENSE'
if (Test-Path -LiteralPath $license) {Copy-Item -LiteralPath $license -Destination (Join-Path $licenses 'LTech27.txt')}
Copy-Item -LiteralPath (Join-Path $root 'THIRD-PARTY-NOTICES.md') -Destination $licenses
Copy-Item -LiteralPath (Join-Path $root 'WickedEngine/LICENSE.txt') -Destination (Join-Path $licenses 'WickedEngine.txt')
Copy-Item -LiteralPath (Join-Path $root 'WickedEngine/third_party_software.txt') -Destination $licenses
$pakFolder = Split-Path -LiteralPath $pakPath
if ($libre) {
    Copy-Item -LiteralPath (Join-Path $pakFolder 'licenses') -Destination (Join-Path $licenses 'LibreQuake') -Recurse
} else { foreach ($folder in @($pakFolder, (Split-Path -LiteralPath $pakFolder))) {
    $notice = Join-Path $folder 'SLICNSE.TXT'
    if (Test-Path -LiteralPath $notice -PathType Leaf) {
        Copy-Item -LiteralPath $notice -Destination $licenses
        break
    }
} }
$instructions = if ($libre) { 'librequake-play.txt' } else { 'episode-play.txt' }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot "quake_assets/$instructions") -Destination (Join-Path $stage 'PLAY.txt')
# Publish complete content trees so that no textures or levels from an earlier package leak into this one.
$installed = @()
$saved = @()
$packagePrefix = (Resolve-Path -LiteralPath $packagePath).Path.TrimEnd('\') + '\'
function CheckedChild([string]$path) {
    $resolved = [IO.Path]::GetFullPath($path)
    if (!$resolved.StartsWith($packagePrefix,[StringComparison]::OrdinalIgnoreCase)) {throw "Outside package: $resolved"}
    return $resolved
}
try {
    foreach ($entry in 'content','licenses','scripts','daslib','PLAY.txt') {
        $dest = CheckedChild (Join-Path $packagePath $entry)
        if (Test-Path -LiteralPath $dest) {
            Move-Item -LiteralPath $dest -Destination (CheckedChild (Join-Path $stage "old-$entry"))
            $saved += $entry
        }
        Move-Item -LiteralPath (CheckedChild (Join-Path $stage $entry)) -Destination $dest
        $installed += $entry
    }
} catch {
    foreach ($entry in $installed) {
        Move-Item -LiteralPath (CheckedChild (Join-Path $packagePath $entry)) -Destination (CheckedChild (Join-Path $stage $entry))
    }
    foreach ($entry in $saved) {
        Move-Item -LiteralPath (CheckedChild (Join-Path $stage "old-$entry")) -Destination (CheckedChild (Join-Path $packagePath $entry))
    }
    throw
}
Remove-Item -LiteralPath (CheckedChild $stage) -Recurse -Force
Write-Output (Join-Path $packagePath 'quake_client.exe')
