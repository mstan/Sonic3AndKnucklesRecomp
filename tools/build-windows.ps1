# Product inputs for the shared MinGW build command.
param(
  [string]$Version = '0.8.0',
  [string]$BuildDir = 'build-release',
  [string]$Sonic3Rom = '',
  [string]$Sonic3KRom = '',
  [string]$KnucklesRom = '',
  [string]$Python = 'python',
  [string]$EngineRoot = '',
  [int]$Jobs = 3,
  [switch]$NoPackage
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$engine = if ($EngineRoot) { $EngineRoot } elseif ($env:GENESIS_RECOMP_ROOT) { $env:GENESIS_RECOMP_ROOT } else { Join-Path $root 'segagenesisrecomp' }
if (-not $Sonic3Rom) { $Sonic3Rom = Join-Path $root 'game/sonic3/sonic3.bin' }
if (-not $Sonic3KRom) { $Sonic3KRom = Join-Path $root 'game/sonic3k/sonic3k.bin' }
if (-not $KnucklesRom) { $KnucklesRom = Join-Path $root 'game/sandk/sandk.bin' }
$profile = if ($NoPackage) { 'quick' } else { 'release' }
& "$engine/tools/build_windows.ps1" -ProjectRoot $root -BuildDir $BuildDir -Profile $profile `
  -Python $Python -EngineRoot $engine -Jobs $Jobs -CMakeArgs @("-DS3_BUILD_VERSION=$Version") -Rom @($Sonic3Rom,$Sonic3KRom,$KnucklesRom) -Prefix @('sonic3','sonic3k','sandk') -Target @('Sonic3Recomp','Sonic3KRecomp','SonicAndKnucklesRecomp','scd_pack_validate')
if (-not $NoPackage) {
  $build = if ([IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $root $BuildDir }
  & "$PSScriptRoot/make_release.ps1" -Version $Version -BuildDir "$build/bin" -Python $Python -EngineRoot $engine
}
