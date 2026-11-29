# From a disc image to a game folder that plays:
#   scripts\prepare.ps1 -Iso <SSX 3 image.iso> -Out <folder>
#
#   1. copies the disc's files to <folder>\game (skipped when they are there already)
#   2. checks default.xbe is a release this port supports
#   3. recompiles it (scripts\regen.py --full) and builds (scripts\build.cmd)
#   4. puts ssx3.exe, SDL3.dll and the licences next to game\
#
# Needs what scripts\build.cmd needs (VS 2022 Build Tools, LLVM, the Vulkan SDK) and
# Python 3 (py launcher). Exit codes: 0 done, 10 not a supported release, 20 the
# image could not be read, 30 recompiling failed, 40 building failed.
param(
    [Parameter(Mandatory)] [string]$Iso,
    [Parameter(Mandatory)] [string]$Out
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot

# The releases this port is built for: SHA-1 of default.xbe -> name.
$supported = @{
    '1ad088aae763854a54a3f61dc53b13b972debdd1' = 'SSX 3 (Europe) (En,Fr,De,Es), original Xbox'
    'f077e2884e4d72a7d1e06bcfe6075aebfe6e63ab' = 'SSX 3 (USA), original Xbox'
}

function Get-Sha1([string]$path) {
    (Get-FileHash -Algorithm SHA1 -LiteralPath $path).Hash.ToLowerInvariant()
}

$game = Join-Path $Out 'game'
$xbe = Join-Path $game 'default.xbe'
New-Item -ItemType Directory -Force $Out | Out-Null

if (-not ((Test-Path -LiteralPath $xbe) -and $supported.ContainsKey((Get-Sha1 $xbe)))) {
    Write-Host "Copying the game's files from the disc image..."
    & py -3 (Join-Path $PSScriptRoot 'xdvdfs.py') extract $Iso $game
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $xbe)) {
        Write-Host "The disc image could not be read: $Iso"
        exit 20
    }
}

$sha = Get-Sha1 $xbe
if (-not $supported.ContainsKey($sha)) {
    Write-Host "This disc's default.xbe (SHA-1 $sha) is not a release this port supports yet."
    Write-Host "Supported: $($supported.Values -join '; ')"
    exit 10
}
Write-Host "Found $($supported[$sha])."

Write-Host 'Recompiling the game for this PC...'
& py -3 (Join-Path $PSScriptRoot 'regen.py') --full --xbe $xbe
if ($LASTEXITCODE -ne 0) { exit 30 }
# The analysis the disassembler wants beside the XBE; not part of the game.
Remove-Item -LiteralPath (Join-Path $game 'default_analysis.json') -ErrorAction SilentlyContinue

Write-Host 'Building...'
& cmd /c (Join-Path $PSScriptRoot 'build.cmd')
if ($LASTEXITCODE -ne 0) { exit 40 }

$build = Join-Path $root 'build'
foreach ($f in 'ssx3.exe', 'SDL3.dll') { Copy-Item -LiteralPath (Join-Path $build $f) -Destination $Out -Force }
foreach ($f in 'LICENSE', 'NOTICE') { Copy-Item -LiteralPath (Join-Path $root $f) -Destination $Out -Force }
Write-Host "Done: $(Join-Path $Out 'ssx3.exe')"
exit 0
