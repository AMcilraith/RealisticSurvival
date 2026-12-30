# Pack or unpack the encrypted build cache CI uses (see .github/workflows/build-release.yml).
#
# Caches of a public repo can be read by other people's workflows, and a UE4SS build contains Epic's
# private code (Unreal.lib). So everything is AES-256 encrypted, file names included, with a key derived
# from UE4SS_DEPS_TOKEN: only someone who can already fetch that code can open it.
#
#   ue4ss-cache.ps1 id                                           short public id of the key, for cache names
#   ue4ss-cache.ps1 stage  -Path <cmake build dir> -Out <dir>    collect a UE4SS build for reuse
#   ue4ss-cache.ps1 pack   -Path <dir>  -Out <file.7z>
#   ue4ss-cache.ps1 unpack -Path <file.7z> -Out <dir>            exits 1 if it cannot be opened
param(
    [Parameter(Mandatory, Position = 0)] [ValidateSet('id', 'stage', 'pack', 'unpack')] [string] $Action,
    [string] $Path,
    [string] $Out
)
$ErrorActionPreference = 'Stop'

function Get-TokenHash([string] $Purpose) {
    if (-not $env:UE4SS_DEPS_TOKEN) { throw 'UE4SS_DEPS_TOKEN is not set' }
    $hmac = New-Object Security.Cryptography.HMACSHA256 (, [Text.Encoding]::UTF8.GetBytes($env:UE4SS_DEPS_TOKEN))
    -join ($hmac.ComputeHash([Text.Encoding]::UTF8.GetBytes($Purpose)) | ForEach-Object { $_.ToString('x2') })
}

function Get-CacheKey {
    $key = Get-TokenHash 'ue4ss-build-cache-v1'
    if ($env:GITHUB_ACTIONS) { Write-Host "::add-mask::$key" }
    $key
}

if ($Action -ne 'id' -and -not ($Path -and $Out)) { throw "$Action needs -Path and -Out" }
switch ($Action) {
    'id' { (Get-TokenHash 'ue4ss-build-cache-id').Substring(0, 8) }
    'stage' {
        # The layout SDF/cmake/PrebuiltUE4SS.cmake expects under UE4SS_PREBUILT_DIR.
        $libs = Join-Path $Out 'Game__Shipping__Win64/lib'
        New-Item -ItemType Directory -Force $libs | Out-Null
        Copy-Item (Join-Path $Path 'Game__Shipping__Win64/lib/*.lib') $libs
        $deps = Get-ChildItem (Join-Path $Path '_deps') -Directory | Where-Object { $_.Name -match '-(src|build)$' }
        foreach ($dep in $deps) {
            # /E keeps empty folders: some are on the include path, and CMake rejects missing ones.
            robocopy $dep.FullName (Join-Path $Out "_deps/$($dep.Name)") *.h *.hpp *.inl *.inc *.ipp /E /XD .git /NFL /NDL /NJH /NJS /NP | Out-Null
            if ($LASTEXITCODE -ge 8) { throw "robocopy failed for $($dep.Name) ($LASTEXITCODE)" }
        }
    }
    'pack' {
        if (Test-Path $Out) { Remove-Item $Out }
        # A full path: 7z stores a relative one's folders in the archive, but not a full one's.
        $files = Join-Path (Resolve-Path $Path).ProviderPath '*'
        & 7z a -t7z -mx=1 -mhe=on "-p$(Get-CacheKey)" -bso0 -bsp0 $Out $files
        if ($LASTEXITCODE) { throw "7z failed ($LASTEXITCODE)" }
        Write-Host ('Packed {0:N0} MB, encrypted' -f ((Get-Item $Out).Length / 1MB))
    }
    'unpack' {
        & 7z x -y "-p$(Get-CacheKey)" -bso0 -bsp0 "-o$Out" $Path
        if ($LASTEXITCODE) { Write-Host "Cannot open $Path (token changed or file damaged)"; exit 1 }
    }
}
# robocopy uses 1-7 for success.
exit 0
