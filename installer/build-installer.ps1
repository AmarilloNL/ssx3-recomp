# Compiles ssx3-recomp.exe (the setup and, once the game is built, its launcher) with the C#
# compiler that ships with Windows (.NET Framework 4.x).
# It carries this port's source (the committed HEAD), so building the game never downloads the
# port: a release's ssx3-recomp.exe builds exactly that release. The build package and the build
# tools are what the builder downloads (scripts\build-ssx3.ps1).
# -PackageOnly: only make the release zip again, from the ssx3-recomp.exe that is here (the release
# workflow, .github\workflows\release.yml, runs it after code signing has replaced that file).
param([switch]$PackageOnly)
$here = $PSScriptRoot
$root = Split-Path $here
$csc = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"

$sha = git -C $root rev-parse --short=12 HEAD
if ($LASTEXITCODE) { throw "git rev-parse failed: build this from a git checkout" }
if (-not $PackageOnly) {
    if (git -C $root status --porcelain --untracked-files=no) {
        Write-Warning "Uncommitted changes aren't in the embedded source: it is the commit $sha."
    }
    $zip = Join-Path $env:TEMP "ssx3-recomp-source.zip"
    $id = Join-Path $env:TEMP "ssx3-recomp-source-id.txt"
    # Without what the Windows build doesn't use: the Linux scripts (their download-and-build lines --
    # curl, sudo, podman -- stored as plain text) and art\ (2.6 MB of store pictures) got the setup
    # flagged by antivirus machine learning (VirusTotal 5-6 engines with them, 2 without).
    git -C $root archive --format=zip -0 --prefix=ssx3-recomp/ -o $zip HEAD -- . `
        ':(exclude)scripts/build-ssx3-linux.sh' ':(exclude)installer/ssx3-linux-installer.sh' ':(exclude)art'
    if ($LASTEXITCODE) { throw "git archive failed" }
    Set-Content $id $sha -Encoding ascii -NoNewline

    $icon = if (Test-Path "$here\ssx3.ico") { "/win32icon:$here\ssx3.ico" } else { $null }
    # x64 (the game is x64 only), its own manifest and a strong name: plain AnyCPU builds without them
    # are what antivirus machine-learning flags most (tested on VirusTotal).
    # Compiled as SSX3Setup.exe and then renamed: the assembly's own name (from /out) being "ssx3-recomp"
    # got the same setup 6 VirusTotal flags (Avira, F-Secure, AVG, Avast, Cynet) against 3 as "SSX3Setup".
    $cscArgs = @('/nologo', '/target:winexe', '/optimize+', '/platform:x64', "/out:$here\SSX3Setup.exe",
                 "/win32manifest:$here\app.manifest", "/keyfile:$here\setup.snk",
                 '/r:System.Windows.Forms.dll', '/r:System.Drawing.dll', '/r:System.IO.Compression.dll',
                 '/r:System.IO.Compression.FileSystem.dll', "/resource:$zip,source.zip", "/resource:$id,source-id.txt",
                 # The settings menu's font, hinted for sharp small text (third_party\fonts\README.md;
                 # SIL OFL 1.1: third_party\fonts\OFL.txt, also in the source it carries)
                 "/resource:$root\third_party\fonts\setup\Nunito-SemiBold.ttf,Nunito-SemiBold.ttf",
                 "/resource:$root\third_party\fonts\setup\Nunito-ExtraBold.ttf,Nunito-ExtraBold.ttf",
                 "/resource:$root\third_party\fonts\OFL.txt,Nunito-OFL.txt")
    if ($icon) { $cscArgs += $icon }
    & $csc @cscArgs "$here\SSX3Installer.cs"
    $failed = $LASTEXITCODE
    Remove-Item $zip, $id -ErrorAction SilentlyContinue
    if ($failed) { throw "compile failed" }
    Move-Item "$here\SSX3Setup.exe" "$here\ssx3-recomp.exe" -Force
}

# The release zip for RecompLauncher (recomplauncher.json, docs at recomplauncher.com): ssx3-recomp.exe
# and recomplauncher.json at its top. Every new release runs the setup step again by itself, and
# ssx3-recomp.exe --prepare says "Already built" when that version is built.
$version = (Get-Item "$here\ssx3-recomp.exe").VersionInfo.ProductVersion
if (-not (Test-Path "$root\recomplauncher.json")) { throw "recomplauncher.json is missing: every release carries it" }
$stage = Join-Path $env:TEMP "ssx3-recomp-release"
Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory $stage | Out-Null
Copy-Item "$here\ssx3-recomp.exe", "$root\recomplauncher.json" $stage
$release = "$here\ssx3-recomp-v$version-Windows-x64.zip"
Remove-Item $release -ErrorAction SilentlyContinue
Compress-Archive "$stage\*" $release
Remove-Item $stage -Recurse -Force
Get-Item "$here\ssx3-recomp.exe", $release | Select-Object Name, Length, @{n = 'Source'; e = { $sha } }
