[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string] $ObsSourceDir,
    [string] $ObsInstallDir = 'C:\Program Files\obs-studio',
    [string] $InnoCompiler = 'ISCC.exe',
    [string] $BuildDir = 'build/native',
    [string] $OutputDir = 'dist'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Invoke-Checked {
    param([string] $Command, [string[]] $Arguments)
    & $Command @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Command failed with exit code $LASTEXITCODE."
    }
}

$root = Split-Path -Parent $PSScriptRoot
$versionPattern = '^project\(hot-sfxd VERSION ([0-9]+\.[0-9]+\.[0-9]+) '
$versionLine = Select-String -LiteralPath (Join-Path $root 'CMakeLists.txt') -Pattern $versionPattern
if (-not $versionLine) { throw 'Could not read the project version from CMakeLists.txt.' }
$version = $versionLine.Matches[0].Groups[1].Value
$output = New-Item -ItemType Directory -Force -Path $OutputDir
$build = New-Item -ItemType Directory -Force -Path $BuildDir
$obsSource = (Resolve-Path -LiteralPath $ObsSourceDir).Path
$obsInstall = (Resolve-Path -LiteralPath $ObsInstallDir).Path
$compiler = (Get-Command $InnoCompiler -CommandType Application).Source

Invoke-Checked cmake @('-S', $root, '-B', $build.FullName, '-G', 'Visual Studio 17 2022', '-A', 'x64',
    "-DOBS_SOURCE_DIR=$obsSource", "-DOBS_INSTALL_DIR=$obsInstall", '-DBUILD_TESTING=ON')
Invoke-Checked cmake @('--build', $build.FullName, '--config', 'Release')
Invoke-Checked ctest @('--test-dir', $build.FullName, '-C', 'Release', '--output-on-failure')
Invoke-Checked cmake @('--install', $build.FullName, '--config', 'Release', '--prefix', $output.FullName)

$stage = Join-Path $output.FullName 'hot-sfxd'
$stem = "Hot-sfxD-$version-Windows-x64"
Invoke-Checked $compiler @("/DPluginVersion=$version", "/DStagingDir=$stage", "/O$($output.FullName)",
    (Join-Path $root 'installer/Hot-sfxD.iss'))
$zip = Join-Path $output.FullName "$stem.zip"
Compress-Archive -LiteralPath $stage -DestinationPath $zip -Force

$checksums = foreach ($path in @((Join-Path $output.FullName "$stem-Setup.exe"), $zip)) {
    $digest = Get-FileHash -LiteralPath $path -Algorithm SHA256
    "$($digest.Hash.ToLowerInvariant())  $([IO.Path]::GetFileName($path))"
}
Set-Content -LiteralPath (Join-Path $output.FullName 'SHA256SUMS.txt') -Value $checksums -Encoding ascii
