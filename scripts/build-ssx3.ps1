# SSX 3 PC port - one-click builder.
#
# Builds the native PC version from YOUR OWN original Xbox SSX 3 disc image. Nothing from the
# game is downloaded or included: the game code is recompiled on this PC from the default.xbe
# on your disc, and the game's files are copied from your disc next to the game.
#
# Usage: ssx3-recomp.exe runs this. Manually:
#   powershell -ExecutionPolicy Bypass -File scripts\build-ssx3.ps1 [-Iso path] [-DepsZip path] [-NoPause]
# -Iso (or -Game): your SSX 3 disc image (.iso), or the extracted disc's folder (or its default.xbe).
# -DepsZip: the build package (toolkit, SDL3, Vulkan headers and libraries) from a file instead of
#   the download (scripts\build-deps-package.ps1 makes it).
# -NoPause: don't wait for Enter at the end (when driven by the installer).
# Missing build tools are installed; a Visual Studio whose C++ tools are missing or broken has them
# added or repaired by its own installer (Windows asks for permission).
# Exit codes, by what went wrong (ssx3-recomp.exe passes them on): 10-12 the copy of the game,
# 30-32 the build tools, 40 a download, 50 the build itself.
param([Alias('Game')][string]$Iso, [string]$DepsZip, [switch]$NoPause)

$ErrorActionPreference = 'Continue'
$root = (Resolve-Path "$PSScriptRoot\..").Path
$log = "$root\build-ssx3.log"
Start-Transcript -Path $log -Force | Out-Null
# Windows' own folders can be missing from PATH, and even SystemRoot/ComSpec unset (SSX 2012
# issue #15): put them back for this build.
$sys = [Environment]::SystemDirectory
if (-not $env:SystemRoot) { $env:SystemRoot = Split-Path $sys }
if (-not $env:ComSpec) { $env:ComSpec = "$sys\cmd.exe" }
foreach ($dir in "$sys\WindowsPowerShell\v1.0", "$sys\Wbem", $sys) {
    if (($env:Path -split ';' | ForEach-Object { $_.TrimEnd('\') }) -notcontains $dir) { $env:Path = "$dir;$env:Path" }
}

# The releases this port is built for (the recompilation config matches exactly these):
# SHA-1 of default.xbe -> name.
$Supported = @{
    '1ad088aae763854a54a3f61dc53b13b972debdd1' = 'SSX 3 (Europe) (En,Fr,De,Es), original Xbox'
    'f077e2884e4d72a7d1e06bcfe6075aebfe6e63ab' = 'SSX 3 (USA), original Xbox'
}
# The hashes above are of the media-patched default.xbe that xiso images carry (the disc check's jge made a
# jmp). A full, unpatched disc dump (as Redump's) has the jge: one byte, patched here to the supported file.
# SHA-1 -> file offset, the byte found there, the byte the supported release has. Only the copy in
# dist\SSX3\game is changed, never the disc image, and only when the result is a supported release.
$Repairable = @{
    'ba876cc11ad38650eac9831b1c7f8c4dbf7c5ba9' = @(0x1740F3, 0x7D, 0xEB)   # Europe, full disc dump
    '8906a2ab757a3941af9e6c90269017aedfe4e898' = @(0x17401B, 0x7D, 0xEB)   # USA, full disc dump
}
# The build package (no game code): xboxrecomp v0.18.0 with patches\xboxrecomp-v0.18.0-ssx3.patch,
# SDL3 3.4.20 for Visual C++, and the Vulkan SDK 1.4.363's headers, vulkan-1.lib and glslang.
$DepsPackage = 'deps-10'
$DepsPackageUrl = "https://github.com/AmarilloNL/ssx3-recomp/releases/download/$DepsPackage/ssx3-deps-10.zip"
$Dist = "$root\dist\SSX3"

function Step($text) { Write-Host ""; Write-Host "==> $text" -ForegroundColor Cyan }
function Fail($text, [int]$code = 50) {
    Write-Host ""; Write-Host "ERROR: $text" -ForegroundColor Red
    Write-Host "Details are in $log"
    Stop-Transcript | Out-Null
    if (-not $NoPause) { Read-Host "Press Enter to close" }
    exit $code
}
# Portable tools come first: the builder only downloads them when the PC's own copy is missing
# or too old.
function Refresh-Path {
    $env:PATH = "$root\tools\portable\cmake\bin;$root\tools\portable\ninja;" +
                [Environment]::GetEnvironmentVariable('PATH', 'Machine') + ';' +
                [Environment]::GetEnvironmentVariable('PATH', 'User') + ';' +
                "C:\Program Files\CMake\bin;C:\Program Files\LLVM\bin;$env:LOCALAPPDATA\Microsoft\WinGet\Links"
}
function Get-Sha1([string]$path) { (Get-FileHash -Algorithm SHA1 -LiteralPath $path).Hash.ToLowerInvariant() }

Write-Host ""
Write-Host "  SSX 3 - native PC port builder" -ForegroundColor Cyan
Write-Host "  ------------------------------"
Write-Host "  You need your OWN legally obtained original Xbox copy of SSX 3 (Europe or USA), dumped to an ISO."
Write-Host "  This builder does not download any game code or data."
Write-Host "  It needs about 15 GB of free space (the build tools, which other software can share, and a"
Write-Host "  copy of the disc's files), an internet connection, and 10-30 minutes the first time."
Write-Host "  Keep this window open until it says DONE."

# ---------------------------------------------------------------- 1. the player's disc
Step "Select your SSX 3 (original Xbox) disc image"
if (-not $Iso) {
    Add-Type -AssemblyName System.Windows.Forms
    $dialog = New-Object System.Windows.Forms.OpenFileDialog
    $dialog.Title = 'Select your own SSX 3 (original Xbox) disc image'
    $dialog.Filter = 'SSX 3 disc image or extracted default.xbe (*.iso, default.xbe)|*.iso;default.xbe'
    if ($dialog.ShowDialog() -ne 'OK') { Fail 'No disc image selected.' 10 }
    $Iso = $dialog.FileName
}
if (-not (Test-Path -LiteralPath $Iso)) { Fail "Your copy of SSX 3 wasn't found: $Iso" 10 }
$GameFolder = $null
if ((Split-Path $Iso -Leaf) -eq 'default.xbe') { $Iso = Split-Path $Iso -Parent }
if (Test-Path -LiteralPath $Iso -PathType Container) {
    if (-not (Test-Path -LiteralPath (Join-Path $Iso 'default.xbe'))) {
        Fail "That folder has no default.xbe: pick the extracted SSX 3 disc's folder, or the disc image (.iso)." 11
    }
    if (-not (Test-Path -LiteralPath (Join-Path $Iso 'data'))) {
        Fail ("That folder has default.xbe but not the rest of the disc (the data folder): " +
              "pick your whole extracted SSX 3 disc's folder, or the disc image (.iso).") 11
    }
    $GameFolder = (Resolve-Path -LiteralPath $Iso).Path
}
Write-Host "Using $Iso"

# ---------------------------------------------------------------- 2. build tools
# winget when it's there, otherwise each tool's official download.
Step "Checking build tools (missing ones are installed)"
Refresh-Path
$hasWinget = [bool](Get-Command winget -ErrorAction SilentlyContinue)
$portable = "$root\tools\portable"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

function Get-ReleaseAsset($repo, $pattern) {
    # The latest release, else the newest that has the file: LLVM 23.1.8 came without its Windows installer (SSX 3 #19).
    foreach ($page in 'releases/latest', 'releases?per_page=20') {
        $releases = Invoke-RestMethod "https://api.github.com/repos/$repo/$page" -Headers @{ 'User-Agent' = 'ssx3-recomp-builder' }
        foreach ($release in $releases) {
            if ($release.prerelease) { continue }
            $asset = $release.assets | Where-Object { $_.name -match $pattern } | Select-Object -First 1
            if ($asset) { return $asset.browser_download_url }
        }
    }
    throw "No Windows download found in the releases of github.com/$repo."
}
function Get-Download($url) {
    $file = Join-Path $env:TEMP ([IO.Path]::GetFileName($url))
    Write-Host "  downloading $url"
    Invoke-WebRequest $url -OutFile $file -UseBasicParsing
    $file
}
function Expand-Portable($zip, $name) {
    $dest = "$portable\$name"
    if (Test-Path $dest) { Remove-Item $dest -Recurse -Force }
    Expand-Archive $zip "$portable\$name-tmp" -Force
    $inner = Get-ChildItem "$portable\$name-tmp" -Directory
    if ($inner.Count -eq 1 -and -not (Get-ChildItem "$portable\$name-tmp" -File)) { Move-Item $inner[0].FullName $dest; Remove-Item "$portable\$name-tmp" }
    else { Move-Item "$portable\$name-tmp" $dest }
}
function Install-Tool($cmd, $wingetId, [scriptblock]$fallback) {
    if (Get-Command $cmd -ErrorAction SilentlyContinue) { Write-Host "  ${cmd}: found"; return }
    if ($hasWinget) {
        Write-Host "  installing $wingetId with winget..."
        winget install --id $wingetId -e --silent --accept-source-agreements --accept-package-agreements
        Refresh-Path
    }
    if (-not (Get-Command $cmd -ErrorAction SilentlyContinue)) {
        Write-Host "  installing $cmd from its official download..."
        try { & $fallback } catch { Write-Host "  $_" }
        Refresh-Path
    }
    if (-not (Get-Command $cmd -ErrorAction SilentlyContinue)) { Fail "Installing $cmd failed. Windows may have asked for administrator permission: allow it, or install $cmd yourself." 30 }
}

$installPortableCMake = {
    Expand-Portable (Get-Download (Get-ReleaseAsset 'Kitware/CMake' '^cmake-[\d.]+-windows-x86_64\.zip$')) 'cmake'
}
function Get-CMakeVersion {
    try { [version]((cmake --version | Select-Object -First 1) -replace '^cmake version (\d+\.\d+\.\d+).*$', '$1') }
    catch { [version]'0.0' }
}
Install-Tool 'cmake' 'Kitware.CMake' $installPortableCMake
if ((Get-CMakeVersion) -lt [version]'3.20') {
    Write-Host "  cmake $(Get-CMakeVersion) is too old (3.20 or newer is needed); downloading a portable copy..."
    try { & $installPortableCMake } catch { Write-Host "  $_" }
    Refresh-Path
    if ((Get-CMakeVersion) -lt [version]'3.20') { Fail "CMake 3.20 or newer is needed (found $(Get-CMakeVersion))." 30 }
}
Install-Tool 'ninja' 'Ninja-build.Ninja' {
    Expand-Portable (Get-Download (Get-ReleaseAsset 'ninja-build/ninja' '^ninja-win\.zip$')) 'ninja'
}
# clang for the MSVC ABI (the Vulkan renderer needs its GNU C extensions). Other tools can put a
# clang made for MinGW on PATH, which links against another C library: skipped.
function Find-Clang {
    $found = @("$env:ProgramFiles\LLVM\bin\clang.exe") + @(Get-Command clang.exe -All -ErrorAction SilentlyContinue).Source
    foreach ($clang in $found | Where-Object { $_ -and (Test-Path $_) } | Select-Object -Unique) {
        $info = (& $clang --version 2>$null) -join "`n"
        $dir = Split-Path $clang
        if ($info -match 'version (\d+)' -and [int]$Matches[1] -ge 20 -and $info -match 'Target: \S+-windows-msvc' -and
            (Test-Path "$dir\clang-cl.exe") -and (Test-Path "$dir\lld-link.exe")) { return $clang }
        Write-Host "  not using $clang (version 20 or newer for MSVC, with clang-cl and lld-link, is needed): $(($info -split "`n")[0..1] -join ', ')"
    }
}
$clang = Find-Clang
if (-not $clang -and $hasWinget) {
    Write-Host "  installing LLVM.LLVM with winget..."
    winget install --id LLVM.LLVM -e --silent --accept-source-agreements --accept-package-agreements
    $clang = Find-Clang
}
if (-not $clang) {
    Write-Host "  installing LLVM from its official download..."
    Write-Host "  Windows will ask for administrator permission; please allow it." -ForegroundColor Yellow
    try {
        $installer = Get-Download (Get-ReleaseAsset 'llvm/llvm-project' '^LLVM-[\d.]+-win64\.(msi|exe)$')
        if ($installer -like '*.msi') { Start-Process msiexec -ArgumentList "/i `"$installer`" /qn /norestart" -Verb RunAs -Wait }
        else { Start-Process $installer -ArgumentList '/S' -Verb RunAs -Wait }
    } catch { Write-Host "  $_" }
    $clang = Find-Clang
}
if (-not $clang) { Fail "No suitable clang found: LLVM 20 or newer for Windows (x86_64-pc-windows-msvc) is needed." 30 }
$llvm = Split-Path $clang
Write-Host "  clang: $clang"

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsFilter = '-products', '*', '-version', '17.0', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64'
function Test-Msvc { (Test-Path $vswhere) -and (& $vswhere @vsFilter -property installationPath) }
$vsComponents = '--add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 ' +
                '--add Microsoft.VisualStudio.Component.Windows11SDK.26100'
$vsInstaller = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\setup.exe"
# Visual Studio's own installer on an installation there: modify adds the C++ tools it lacks, repair
# puts back broken or missing files. Windows asks for permission once.
function Invoke-VsInstaller([string]$Verb, [string]$Path) {
    if (-not (Test-Path $vsInstaller) -or -not $Path) { return }
    Write-Host "  installing Visual Studio C++ build tools ($Verb of $Path)."
    Write-Host "  Windows will ask for administrator permission; please allow it." -ForegroundColor Yellow
    $a = "$Verb --installPath `"$Path`" --quiet --norestart" + $(if ($Verb -eq 'modify') { " $vsComponents" } else { '' })
    try { Start-Process $vsInstaller -ArgumentList $a -Verb RunAs -Wait } catch { Write-Host "  $_" }
}
if (-not (Test-Msvc)) {
    if (Test-Path $vswhere) { Invoke-VsInstaller 'modify' (& $vswhere -products * -version 17.0 -latest -property installationPath) }
}
if (-not (Test-Msvc)) {
    Write-Host "  installing Visual Studio 2022 Build Tools (C++ libraries + Windows SDK)."
    Write-Host "  Windows will ask for administrator permission; please allow it." -ForegroundColor Yellow
    $vsArgs = "--quiet --wait --norestart $vsComponents"
    if ($hasWinget) {
        winget install --id Microsoft.VisualStudio.2022.BuildTools -e --accept-source-agreements --accept-package-agreements --override $vsArgs
    }
    if (-not (Test-Msvc)) {
        try { Start-Process (Get-Download 'https://aka.ms/vs/17/release/vs_BuildTools.exe') -ArgumentList $vsArgs -Verb RunAs -Wait }
        catch { Write-Host "  $_" }
    }
    if (-not (Test-Msvc)) { Fail "Installing the Visual Studio Build Tools failed. Windows may have asked for administrator permission: allow it, or install them yourself." 30 }
} else { Write-Host "  Visual Studio C++ build tools: found" }
# The C++ headers and libraries of that installation (vcvars64.bat): clang/lld take INCLUDE and LIB.
$vsPath = & $vswhere -latest @vsFilter -property installationPath
$vcvars = "$vsPath\VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path "$sys\cmd.exe")) {
    Fail "Windows' command prompt ($sys\cmd.exe) is missing or blocked on this PC. Run 'sfc /scannow' as administrator to restore it." 31
}
# vcvars64.bat runs with Windows' own folders as PATH: a PATH entry with quotes in it makes it stop with
# "\Microsoft was unexpected at this time" (ssx-recomp #42). Only its INCLUDE/LIB/... are used.
function Invoke-VcVars($rest) {
    $path = $env:PATH
    $env:PATH = "$sys;$env:SystemRoot;$sys\Wbem;$sys\WindowsPowerShell\v1.0"
    try { & "$sys\cmd.exe" /c "`"$vcvars`" $rest" } finally { $env:PATH = $path }
}
function Import-VcVars {
    if (-not (Test-Path $vcvars)) { return }
    Invoke-VcVars ">nul 2>&1 & set" | ForEach-Object {
        if ($_ -match '^(INCLUDE|LIB|LIBPATH|VCToolsInstallDir|VCToolsVersion|VCINSTALLDIR|VSINSTALLDIR|WindowsSdkDir|WindowsSDKVersion|UniversalCRTSdkDir|UCRTVersion)=(.*)$') {
            Set-Item "env:$($Matches[1])" $Matches[2]
        }
    }
}
function Test-Lib($name) { [bool]($env:LIB -split ';' | Where-Object { $_ -and (Test-Path "$_\$name") }) }
function Use-VcVars { Import-VcVars; return (Test-Path $vcvars) -and (Test-Lib 'msvcrt.lib') }
if (-not (Use-VcVars)) {
    Write-Host "  The Visual Studio C++ build tools in $vsPath are incomplete; adding what's missing." -ForegroundColor Yellow
    Invoke-VsInstaller 'modify' $vsPath
    if (-not (Use-VcVars)) { Invoke-VsInstaller 'repair' $vsPath }
    if (-not (Use-VcVars)) {
        Write-Host "  vcvars64.bat says:"   # why it didn't set up the C++ libraries, for the log
        Invoke-VcVars "2>&1" | ForEach-Object { Write-Host "    $_" }
        Write-Host "  LIB=$env:LIB"
        Fail ("The Visual Studio C++ build tools in $vsPath are incomplete and couldn't be repaired. Open the Visual Studio " +
              "Installer, choose Modify and tick 'MSVC v143 - VS 2022 C++ x64/x86 build tools' and a Windows SDK.") 31
    }
}
$kits = "${env:ProgramFiles(x86)}\Windows Kits\10"
function Find-WinSdk { Get-ChildItem "$kits\Lib\10.*\um\x64\kernel32.lib" -ErrorAction SilentlyContinue | Sort-Object FullName | Select-Object -Last 1 }
if (-not ((Test-Lib 'kernel32.lib') -and (Test-Lib 'ucrt.lib'))) {
    if (-not (Find-WinSdk)) {
        Write-Host "  The Windows SDK is missing; adding it to Visual Studio."
        Write-Host "  Windows will ask for administrator permission; please allow it." -ForegroundColor Yellow
        try { Start-Process $vsInstaller -ArgumentList "modify --installPath `"$vsPath`" --add Microsoft.VisualStudio.Component.Windows11SDK.26100 --quiet --norestart" -Verb RunAs -Wait }
        catch { Write-Host "  $_" }
        Import-VcVars
    }
    $sdkLib = Find-WinSdk
    if ($sdkLib -and -not ((Test-Lib 'kernel32.lib') -and (Test-Lib 'ucrt.lib'))) {
        $ver = $sdkLib.Directory.Parent.Parent.Name
        $env:LIB = "$env:LIB;$kits\Lib\$ver\um\x64;$kits\Lib\$ver\ucrt\x64"
        $env:INCLUDE = "$env:INCLUDE;$kits\Include\$ver\ucrt;$kits\Include\$ver\um;$kits\Include\$ver\shared;$kits\Include\$ver\winrt;$kits\Include\$ver\cppwinrt"
        $env:WindowsSdkDir = "$kits\"; $env:WindowsSDKVersion = "$ver\"; $env:UniversalCRTSdkDir = "$kits\"; $env:UCRTVersion = $ver
    }
    if (-not ((Test-Lib 'kernel32.lib') -and (Test-Lib 'ucrt.lib'))) {
        Fail "The Windows SDK (kernel32.lib) was not found. Open the Visual Studio Installer, choose Modify, and tick 'Windows 11 SDK' under Individual components." 31
    }
}
Write-Host "  Using the C++ tools in $vsPath (MSVC $env:VCToolsVersion, Windows SDK $($env:WindowsSDKVersion.TrimEnd('\')))"

# Python 3.10 or newer runs the recompiler (the toolkit's tools), with capstone for its disassembler.
function Find-Python {
    foreach ($cmd in @(@('py', '-3'), @('python'))) {
        if (-not (Get-Command $cmd[0] -ErrorAction SilentlyContinue)) { continue }
        $rest = @($cmd | Select-Object -Skip 1)
        $v = & $cmd[0] @rest -c "import sys; print('%d.%d' % sys.version_info[:2])" 2>$null
        if ($v -and [version]$v -ge [version]'3.10') { return ,$cmd }
    }
}
$python = Find-Python
if (-not $python -and $hasWinget) {
    Write-Host "  installing Python.Python.3.13 with winget..."
    winget install --id Python.Python.3.13 -e --silent --scope user --accept-source-agreements --accept-package-agreements
    Refresh-Path
    $python = Find-Python
}
if (-not $python) {
    Write-Host "  installing Python from its official download..."
    try {
        $installer = Get-Download 'https://www.python.org/ftp/python/3.13.1/python-3.13.1-amd64.exe'
        Start-Process $installer -ArgumentList '/quiet', 'InstallAllUsers=0', 'PrependPath=1', 'Include_launcher=1' -Wait
    } catch { Write-Host "  $_" }
    Refresh-Path
    $python = Find-Python
}
if (-not $python) { Fail "Python 3.10 or newer is needed and couldn't be installed. Install it from python.org yourself." 32 }
$pyExe = $python[0]
$pyPre = @($python | Select-Object -Skip 1)
function Invoke-Python { & $pyExe @pyPre @args }
Write-Host "  python: $($python -join ' ') ($(Invoke-Python -c 'import sys; print(sys.version.split()[0])'))"
Invoke-Python -c "import capstone; assert capstone.__version__ == '5.0.7'" 2>$null | Out-Null
if ($LASTEXITCODE -ne 0) {
    Write-Host "  installing capstone 5.0.7 (the disassembler) with pip..."
    Invoke-Python -m pip install --user --disable-pip-version-check --quiet 'capstone==5.0.7'
    if ($LASTEXITCODE -ne 0) { Fail "Installing capstone (python -m pip install capstone==5.0.7) failed." 32 }
}

# ---------------------------------------------------------------- 3. the build package
# Prebuilt and source parts that are not game code: scripts\build-deps-package.ps1 makes it.
$deps = "$root\tools\ssx3-deps"
if (-not (Test-Path "$deps\.version") -or (Get-Content "$deps\.version") -ne $DepsPackage) {
    Step "Getting the build package (toolkit, SDL3, Vulkan)"
    $zip = $DepsZip
    if (-not $zip) {
        $zip = "$env:TEMP\ssx3-$DepsPackage.zip"
        try { Invoke-WebRequest $DepsPackageUrl -OutFile $zip -UseBasicParsing } catch { Fail "Downloading the build package failed (is this PC online?): $_" 40 }
    }
    if (Test-Path $deps) { Remove-Item $deps -Recurse -Force }
    Expand-Archive $zip $deps -Force
    if (-not $DepsZip) { Remove-Item $zip }
    if (-not (Test-Path "$deps\xboxrecomp\CMakeLists.txt")) { Fail "The build package is incomplete (no xboxrecomp in it)." 40 }
    Set-Content "$deps\.version" $DepsPackage
    # The last build's objects are from the old package. The new one's files keep the time the package
    # was made, often before that build, so ninja would keep the old objects (and miss new functions):
    # build anew.
    if (Test-Path "$root\build-player") { Remove-Item "$root\build-player" -Recurse -Force }
} else { Step "Build package already there" }
# A zip keeps its files' local time without a time zone: west of where the package was made, its files
# can be dated later than this PC's clock for a few hours, and ninja then re-runs CMake for ever
# ("manifest 'build.ninja' still dirty after 100 tries"). Nothing in it may be newer than now.
$now = Get-Date
Get-ChildItem $deps -Recurse -File | Where-Object { $_.LastWriteTime -gt $now } | ForEach-Object { $_.LastWriteTime = $now }

# ---------------------------------------------------------------- 4. the game's files
Step "Copying the game's files from your disc"
$game = "$Dist\game"
$xbe = "$game\default.xbe"
New-Item -ItemType Directory -Force $Dist | Out-Null
if ((Test-Path -LiteralPath $xbe) -and $Supported.ContainsKey((Get-Sha1 $xbe))) {
    Write-Host "  already there"
} else {
    if (Test-Path $game) { Remove-Item $game -Recurse -Force }
    if ($GameFolder) {
        robocopy $GameFolder $game /E /NFL /NDL /NJH /NJS /NP | Out-Null
        if ($LASTEXITCODE -ge 8) { Fail "Copying your extracted disc's files failed (robocopy $LASTEXITCODE)." 12 }
    } else {
        Invoke-Python "$root\scripts\xdvdfs.py" extract $Iso $game
        if ($LASTEXITCODE -ne 0) { Fail "Your disc image couldn't be read. Check it is a complete original Xbox SSX 3 disc image." 12 }
    }
}
$fix = $Repairable[(Get-Sha1 $xbe)]
if ($fix) {
    $bytes = [IO.File]::ReadAllBytes($xbe)
    if ($bytes[$fix[0]] -eq $fix[1]) {
        $bytes[$fix[0]] = $fix[2]
        $sum = -join ([Security.Cryptography.SHA1]::Create().ComputeHash($bytes) | ForEach-Object { $_.ToString('x2') })
        if ($Supported.ContainsKey($sum)) {
            [IO.File]::WriteAllBytes($xbe, $bytes)
            Write-Host ("  applied the media patch (one byte, at 0x{0:X}) to this disc's default.xbe" -f $fix[0])
        }
    }
}
$sha = Get-Sha1 $xbe
if (-not $Supported.ContainsKey($sha)) {
    Fail ("This disc's default.xbe (SHA-1 $sha) isn't a release this port supports yet. " +
          "Supported: $($Supported.Values -join '; ').") 11
}
Write-Host "  $($Supported[$sha])"

# ---------------------------------------------------------------- 5. recompile + build
Step "Recompiling SSX 3 for this PC (this takes a while)"
Invoke-Python "$root\scripts\regen.py" --full --xbe $xbe --toolkit "$deps\xboxrecomp"
if ($LASTEXITCODE -ne 0) { Fail "Recompiling the game failed. The details are in build-ssx3.log." 50 }
Remove-Item -LiteralPath "$game\default_analysis.json" -ErrorAction SilentlyContinue   # the disassembler's, not the game's

Step "Building the PC version"
$build = "$root\build-player"
$env:VULKAN_SDK = "$deps\vulkan-sdk"
$cc = ($llvm + '\clang-cl.exe') -replace '\\', '/'
$ld = ($llvm + '\lld-link.exe') -replace '\\', '/'
# The manifest tool by its path: CMake 3.27 and older only look for mt.exe on PATH (#21).
$mt = ($llvm + '\llvm-mt.exe') -replace '\\', '/'
cmake -S $root -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_C_COMPILER=$cc" "-DCMAKE_CXX_COMPILER=$cc" `
      "-DCMAKE_LINKER=$ld" "-DCMAKE_MT=$mt" "-DXBOXRECOMP_DIR=$deps\xboxrecomp" "-DSSX3_SDL3_DIR=$deps\SDL3" "-DVULKAN_SDK_DIR=$deps\vulkan-sdk"
if ($LASTEXITCODE -ne 0) { Fail "Configuring the build failed. The details are in build-ssx3.log." 50 }
cmake --build $build
if ($LASTEXITCODE -ne 0 -or -not (Test-Path "$build\ssx3.exe")) { Fail "The build failed. The details are in build-ssx3.log." 50 }
foreach ($f in "$build\ssx3.exe", "$build\SDL3.dll", "$root\LICENSE", "$root\NOTICE") { Copy-Item -LiteralPath $f $Dist -Force }
# The Visual C++ runtime ssx3.exe links (msvcp140, vcruntime140): its redistributable DLLs from
# that Visual Studio, next to the game, so it starts on a PC without the runtime installed.
$crt = Get-ChildItem "$vsPath\VC\Redist\MSVC\*\x64\Microsoft.VC14*.CRT" -Directory -ErrorAction SilentlyContinue |
       Sort-Object FullName | Select-Object -Last 1
if ($crt) { Copy-Item "$($crt.FullName)\*.dll" $Dist -Force; Write-Host "  Visual C++ runtime: $($crt.FullName)" }
else { Write-Host "  The Visual C++ runtime's DLLs weren't found in $vsPath; the game needs it installed." -ForegroundColor Yellow }
if (Test-Path "$deps\licenses") { Copy-Item "$deps\licenses" "$Dist\licenses" -Recurse -Force }
# The menu's font is compiled into ssx3.exe; its licence goes with it.
New-Item -ItemType Directory -Force "$Dist\licenses" | Out-Null
Copy-Item -LiteralPath "$root\third_party\fonts\OFL.txt" "$Dist\licenses\Nunito-OFL.txt" -Force

Write-Host ""
Write-Host "DONE. Your game is in: $Dist" -ForegroundColor Green
Write-Host "Start it with ssx3.exe (F1 opens the settings). Your saves are kept in Documents\ssx3."
Stop-Transcript | Out-Null
if (-not $NoPause) {
    Start-Process explorer.exe $Dist
    Read-Host "Press Enter to close"
}
exit 0
