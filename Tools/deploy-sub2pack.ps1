<#
.SYNOPSIS
Updates Sub2Pack modpack folders to a new UE4SS build and the current Packaged/ mod files.

.DESCRIPTION
Per pack (each folder containing Subnautica2/Binaries/Win64/ue4ss):
  - UE4SS: replaces dwmapi.dll + UE4SS.dll and the UE4SS-bundled Lua mods with -UE4SSDir's copies,
    takes the new UE4SS-settings.ini (consoles off), and parks UE4SS_Signatures (AOBs written for an
    older game exe can resolve to wrong addresses on a new one) under Disabled/.
  - Mods: refreshes only mod folders the pack already has, from Packaged/ (never adds new ones).
  - Paks: replaces ~mods pak files the pack already has when Packaged/ (or -ExtraPaks) has a newer build.
Anything replaced is backed up to <pack>/Disabled/_backup-<timestamp>/.
#>
param(
    [Parameter(Mandatory)] [string[]] $Packs,
    [Parameter(Mandatory)] [string] $UE4SSDir,   # extracted release: contains dwmapi.dll and ue4ss/
    [string] $SdfDll,                            # freshly built SDF main.dll
    [hashtable] $ExtraPaks = @{}                 # ~mods subfolder name -> folder holding rebuilt pak files
)
$ErrorActionPreference = 'Stop'
$repo     = Split-Path $PSScriptRoot -Parent
$packaged = Join-Path $repo 'Packaged'
$stamp    = Get-Date -Format yyyyMMdd-HHmmss
$bundled  = 'BPML_GenericFunctions', 'BPModLoaderMod', 'CheatManagerEnablerMod', 'ConsoleCommandsMod',
            'ConsoleEnablerMod', 'Keybinds', 'LineTraceMod', 'SplitScreenMod', 'shared'

# Mod folder name -> its source under Packaged/ (the ue4ss/Mods/<name> folder).
$modSources = @{}
Get-ChildItem $packaged -Directory | ForEach-Object {
    $mods = Join-Path $_.FullName 'Subnautica2\Binaries\Win64\ue4ss\Mods'
    if (Test-Path $mods) { Get-ChildItem $mods -Directory | ForEach-Object { $modSources[$_.Name] = $_.FullName } }
}
# ~mods subfolder name -> source folder of pak files under Packaged/.
$pakSources = @{}
Get-ChildItem $packaged -Directory | ForEach-Object {
    $paks = Join-Path $_.FullName 'Subnautica2\Content\Paks\~mods'
    if (Test-Path $paks) { Get-ChildItem $paks -Directory | ForEach-Object { $pakSources[$_.Name] = $_.FullName } }
}
foreach ($k in $ExtraPaks.Keys) { $pakSources[$k] = $ExtraPaks[$k] }

function Backup([string] $pack, [string] $path) {
    $rel = $path.Substring($pack.Length + 1)
    $dest = Join-Path $pack "Disabled\_backup-$stamp\$rel"
    New-Item -ItemType Directory -Force (Split-Path $dest) | Out-Null
    Copy-Item $path $dest -Recurse -Force
}

function Copy-ModFiles([string] $src, [string] $dst) {
    # Mirror files but never ship our .bak-* build backups.
    Get-ChildItem $src -Recurse -File | Where-Object { $_.FullName -notmatch '\\\.bak-' } | ForEach-Object {
        $target = Join-Path $dst $_.FullName.Substring($src.Length + 1)
        New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null
        Copy-Item $_.FullName $target -Force
    }
}

foreach ($pack in $Packs) {
    $win64 = Join-Path $pack 'Subnautica2\Binaries\Win64'
    $ue4ss = Join-Path $win64 'ue4ss'
    if (-not (Test-Path $ue4ss)) { Write-Warning "skip (no ue4ss): $pack"; continue }
    Write-Host "== $pack"

    # UE4SS core
    foreach ($f in (Join-Path $win64 'dwmapi.dll'), (Join-Path $ue4ss 'UE4SS.dll'), (Join-Path $ue4ss 'UE4SS-settings.ini')) {
        if (Test-Path $f) { Backup $pack $f }
    }
    Copy-Item (Join-Path $UE4SSDir 'dwmapi.dll') $win64 -Force
    Copy-Item (Join-Path $UE4SSDir 'ue4ss\UE4SS.dll') $ue4ss -Force
    $ini = Join-Path $ue4ss 'UE4SS-settings.ini'
    (Get-Content (Join-Path $UE4SSDir 'ue4ss\UE4SS-settings.ini')) -replace '^(GuiConsoleEnabled|GuiConsoleVisible|ConsoleEnabled)\s*=.*', '$1 = 0' |
        Set-Content $ini -Encoding ascii
    $sigs = Join-Path $ue4ss 'UE4SS_Signatures'
    if (Test-Path $sigs) {
        $parked = Join-Path $pack "Disabled\ue4ss\UE4SS_Signatures (UE5.6, $stamp)"
        New-Item -ItemType Directory -Force (Split-Path $parked) | Out-Null
        Move-Item $sigs $parked
    }

    # UE4SS-bundled Lua mods
    $mods = Join-Path $ue4ss 'Mods'
    foreach ($b in $bundled) {
        $dst = Join-Path $mods $b
        $src = Join-Path $UE4SSDir "ue4ss\Mods\$b"
        if ((Test-Path $dst) -and (Test-Path $src)) { Backup $pack $dst; Copy-ModFiles $src $dst }
    }

    # Our mods: refresh only those already present
    foreach ($dir in Get-ChildItem $mods -Directory) {
        if ($bundled -contains $dir.Name -or -not $modSources.ContainsKey($dir.Name)) { continue }
        Backup $pack $dir.FullName
        Copy-ModFiles $modSources[$dir.Name] $dir.FullName
        Write-Host "   mod  $($dir.Name)"
    }
    if ($SdfDll -and (Test-Path (Join-Path $mods 'SDF\dlls'))) {
        Copy-Item $SdfDll (Join-Path $mods 'SDF\dlls\main.dll') -Force
        Write-Host '   SDF  main.dll'
    }

    # Paks: replace files the pack already has
    $paks = Join-Path $pack 'Subnautica2\Content\Paks\~mods'
    if (Test-Path $paks) {
        foreach ($dir in Get-ChildItem $paks -Directory) {
            if (-not $pakSources.ContainsKey($dir.Name)) { continue }
            foreach ($f in Get-ChildItem $dir.FullName -File) {
                $src = Join-Path $pakSources[$dir.Name] $f.Name
                if (Test-Path $src) { Backup $pack $f.FullName; Copy-Item $src $f.FullName -Force; Write-Host "   pak  $($dir.Name)\$($f.Name)" }
            }
        }
    }
}
