<#
.SYNOPSIS
Re-maps a folder of cooked legacy assets to a new .usmap and repacks it as an IoStore mod pak.

.DESCRIPTION
Unversioned cooked properties are encoded against a specific class schema (the usmap).
After a game update the schema can change, so each asset is decoded with the mappings it
was cooked against (-OldMappings) and re-encoded with the new build's mappings (-NewUsmap),
then packed with retoc for the game's engine version.

-PathRemap rewrites object paths/names inside every asset before re-encoding. Use it when
the update moved or renamed a vanilla asset that the mod overrides or references, otherwise
the override silently stops applying.

.EXAMPLE
# RealisticCraft_Plus (defaults)
Tools/rebuild-pak.ps1 -NewUsmap ManualEdit/Mappings/Subnautica2-5.7.4-141370.usmap

.EXAMPLE
Tools/rebuild-pak.ps1 -NewUsmap ... -SourceDir Source/RealisticCraft_Main -PakName RealisticCraft_P `
    -OutDir Packaged/RealisticCraft/Subnautica2/Content/Paks/~mods/RealisticCraft -PathRemap @{ '/Game/Old/DA_X' = '/Game/New/DA_X' }
#>
param(
    [Parameter(Mandatory)] [string] $NewUsmap,
    # Mappings name (file name without .usmap) in %LOCALAPPDATA%\UAssetGUI\Mappings that the source assets were cooked with.
    [string] $OldMappings = 'Subnautica2-5.6.1-128456',
    [ValidateSet('UE5_6', 'UE5_7')] [string] $EngineVersion = 'UE5_7',
    [string] $SourceDir = 'Source\RealisticCraft_Items',
    [string] $PakName = 'ExtraItems_P',
    [string] $OutDir = 'Packaged\RealisticCraft_Plus\Subnautica2\Content\Paks\~mods\RealisticCraft_Plus',
    # Ordered old->new string replacements applied to each asset's JSON. Longer keys are applied first.
    [hashtable] $PathRemap = @{},
    [string] $UAssetGUI = "$env:USERPROFILE\Downloads\UAssetGUI.exe",
    [string] $GamePaks = 'D:\SteamLibrary\steamapps\common\Subnautica2\Subnautica2\Content\Paks'
)
$ErrorActionPreference = 'Stop'

$repo     = Split-Path $PSScriptRoot -Parent
$srcDir   = if ([IO.Path]::IsPathRooted($SourceDir)) { $SourceDir } else { Join-Path $repo $SourceDir }
$outDir   = if ([IO.Path]::IsPathRooted($OutDir)) { $OutDir } else { Join-Path $repo $OutDir }
$mapDir   = Join-Path $env:LOCALAPPDATA 'UAssetGUI\Mappings'
$work     = Join-Path ([IO.Path]::GetTempPath()) "rebuild-$PakName-$(Get-Date -Format yyyyMMdd-HHmmss)"
$jsonDir  = Join-Path $work 'json'
$stageDir = Join-Path $work 'legacy'

foreach ($p in $NewUsmap, $UAssetGUI, $srcDir, (Join-Path $mapDir "$OldMappings.usmap")) {
    if (-not (Test-Path $p)) { throw "Missing required path: $p" }
}
if (-not (Get-Command retoc -ErrorAction SilentlyContinue)) { throw 'retoc not found on PATH' }
New-Item -ItemType Directory -Force $outDir | Out-Null

# UAssetGUI resolves mappings by name from its Mappings folder.
$newMappings = [IO.Path]::GetFileNameWithoutExtension($NewUsmap)
if ($newMappings -eq $OldMappings) { throw 'New usmap has the same name as the old mappings; rename it (e.g. include the build CL).' }
Copy-Item $NewUsmap (Join-Path $mapDir "$newMappings.usmap") -Force
Copy-Item $NewUsmap (Join-Path $PSScriptRoot 'Subnautica2.usmap') -Force

function Invoke-UAssetGUI([string[]] $argv) {
    $quoted = $argv | ForEach-Object { if ($_ -match '\s') { "`"$_`"" } else { $_ } }
    $p = Start-Process $UAssetGUI -ArgumentList $quoted -Wait -PassThru -NoNewWindow
    if ($p.ExitCode -ne 0) { throw "UAssetGUI $($argv[0]) failed (exit $($p.ExitCode)): $($argv[1])" }
}

# Longest first so a full path is rewritten before any shorter key that is a prefix of it.
$remapKeys = $PathRemap.Keys | Sort-Object Length -Descending

$assets = Get-ChildItem $srcDir -Recurse -Filter *.uasset
if ($assets.Count -eq 0) { throw "No .uasset files in $srcDir" }

foreach ($a in $assets) {
    $rel  = $a.FullName.Substring($srcDir.Length + 1)
    $json = Join-Path $jsonDir ($rel -replace '\.uasset$', '.json')
    $dest = Join-Path $stageDir $rel
    New-Item -ItemType Directory -Force (Split-Path $json), (Split-Path $dest) | Out-Null

    Invoke-UAssetGUI @('tojson', $a.FullName, $json, 'VER_UE5_6', $OldMappings)
    $text = [IO.File]::ReadAllText($json)
    # Lossless decode is required: a RawExport means the old mappings could not parse the export.
    if ($text -match '"\$type":\s*"UAssetAPI\.ExportTypes\.RawExport') {
        throw "$rel decoded as RawExport with $OldMappings; refusing to re-encode partial data."
    }
    $changed = $false
    foreach ($k in $remapKeys) {
        if ($text.Contains($k)) { $text = $text.Replace($k, $PathRemap[$k]); $changed = $true }
    }
    if ($changed) { [IO.File]::WriteAllText($json, $text) }

    Invoke-UAssetGUI @('fromjson', $json, $dest, $newMappings)

    # Bulk texture data is not property-encoded, so it carries over unchanged.
    $ubulk = [IO.Path]::ChangeExtension($a.FullName, '.ubulk')
    if (Test-Path $ubulk) { Copy-Item $ubulk ([IO.Path]::ChangeExtension($dest, '.ubulk')) }
    Write-Host ("remapped {0}{1}" -f $rel, $(if ($changed) { ' (paths rewritten)' } else { '' }))
}

# Back up the existing pak before replacing it.
$backup = Join-Path $outDir ".bak-$(Get-Date -Format yyyyMMdd-HHmmss)"
New-Item -ItemType Directory -Force $backup | Out-Null
Get-ChildItem $outDir -File -Filter "$PakName.*" | Move-Item -Destination $backup

retoc to-zen --version $EngineVersion $stageDir (Join-Path $outDir "$PakName.utoc")
if ($LASTEXITCODE -ne 0) { throw "retoc to-zen failed ($LASTEXITCODE); previous pak is in $backup" }

# Verify: the new container must convert back to legacy against the game's script objects.
$verifyIn = Join-Path $work 'verify_in'
New-Item -ItemType Directory -Force $verifyIn | Out-Null
Copy-Item (Join-Path $GamePaks 'global.*') $verifyIn
Copy-Item (Join-Path $outDir "$PakName.*") $verifyIn
retoc to-legacy --no-shaders --no-script-objects $verifyIn (Join-Path $work 'verify_out')
if ($LASTEXITCODE -ne 0) { throw "Verification to-legacy failed ($LASTEXITCODE)" }

Write-Host "Done. New pak in $outDir (old one in $backup). Work dir: $work"
