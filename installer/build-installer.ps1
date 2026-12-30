# Compiles ssx3-recomp.exe (the setup and, once the game is built, its launcher) for .NET Framework 4.x
# (part of Windows), with Visual Studio's C# compiler (Roslyn): the older compiler that ships with
# Windows makes code that several antivirus engines' machine learning flags (tested on VirusTotal).
# The port's source (the committed HEAD, without the README artwork) goes next to it as
# ssx3-recomp-source.zip, a release file of its own: the exe carries only its commit and SHA-256, so a
# release's ssx3-recomp.exe still builds exactly that release. (An exe with the zip inside is what
# antivirus machine learning flagged, tested on VirusTotal.)
# -PackageOnly: only make the release zip again, from the ssx3-recomp.exe that is here (the release
# workflow, .github\workflows\release.yml, runs it after code signing has replaced that file).
param([switch]$PackageOnly)
$here = $PSScriptRoot
$root = Split-Path $here
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$csc = if (Test-Path $vswhere) {
    & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\Roslyn\csc.exe" | Select-Object -First 1
}
if (-not $PackageOnly -and -not $csc) {
    throw "Visual Studio's C# compiler wasn't found: install Visual Studio or its Build Tools (with MSBuild)."
}

$sha = git -C $root rev-parse --short=12 HEAD
if ($LASTEXITCODE) { throw "git rev-parse failed: build this from a git checkout" }
if (-not $PackageOnly) {
    if (git -C $root status --porcelain --untracked-files=no) {
        Write-Warning "Uncommitted changes aren't in ssx3-recomp-source.zip: it is the commit $sha."
    }
    $zip = "$here\ssx3-recomp-source.zip"
    $id = Join-Path $env:TEMP "ssx3-recomp-source-id.txt"
    $zipSha = Join-Path $env:TEMP "ssx3-recomp-source-sha256.txt"
    git -C $root archive --format=zip --prefix=ssx3-recomp/ -o $zip HEAD -- . ':(exclude)art'
    if ($LASTEXITCODE) { throw "git archive failed" }
    Set-Content $id $sha -Encoding ascii -NoNewline
    Set-Content $zipSha (Get-FileHash $zip -Algorithm SHA256).Hash.ToLowerInvariant() -Encoding ascii -NoNewline

    # Compiled as SnowboardSetup.exe and then renamed: the assembly's own name (from /out) being "ssx3-recomp",
    # and later "SSX3Setup", matched Avira, Avast/AVG, F-Secure and AhnLab detections (on VirusTotal). x64 (the game is x64 only), its own manifest and a
    # strong name: plain AnyCPU builds without them are what antivirus machine learning flags most.
    # Debug information inside the exe: line numbers in a crash's details, and without it McAfee flags most
    # builds (on VirusTotal). /pathmap keeps this PC's folders out of it.
    # 4 KB file alignment and Windows 8 as the oldest Windows (the game needs 10): the same pair the SSX 2012
    # setup uses; without them Microsoft, Fortinet and the McAfee/Trellix engines flag this build (on VirusTotal).
    $cscArgs = @('/nologo', '/target:winexe', '/optimize+', '/debug:embedded', "/pathmap:$here=installer", '/platform:x64', '/filealign:4096', '/subsystemversion:6.02', "/out:$here\SnowboardSetup.exe",
                 "/win32manifest:$here\app.manifest", "/keyfile:$here\setup.snk", "/win32icon:$here\ssx3.ico",
                 '/r:System.Windows.Forms.dll', '/r:System.Drawing.dll', '/r:System.IO.Compression.dll',
                 '/r:System.IO.Compression.FileSystem.dll', "/resource:$id,source-id.txt", "/resource:$zipSha,source-sha256.txt",
                 # The game's menu font, Nunito, hinted for sharp small text (third_party\fonts\README.md;
                 # SIL OFL 1.1: third_party\fonts\OFL.txt, also in the source zip)
                 "/resource:$root\third_party\fonts\setup\Nunito-SemiBold.ttf,Nunito-SemiBold.ttf",
                 "/resource:$root\third_party\fonts\setup\Nunito-ExtraBold.ttf,Nunito-ExtraBold.ttf",
                 "/resource:$root\third_party\fonts\OFL.txt,Nunito-OFL.txt")
    & $csc @cscArgs "$here\SSX3Installer.cs"
    $failed = $LASTEXITCODE
    Remove-Item $id, $zipSha -ErrorAction SilentlyContinue
    if ($failed) { throw "compile failed" }
    Move-Item "$here\SnowboardSetup.exe" "$here\ssx3-recomp.exe" -Force
}

# The release zip for RecompLauncher (recomplauncher.json, docs at recomplauncher.com): ssx3-recomp.exe
# and recomplauncher.json at its top. Every new release runs the setup step again by itself, and
# ssx3-recomp.exe --prepare says "Already built" when that version is built. The exe downloads its
# source, so upload this next to ssx3-recomp.exe and ssx3-recomp-source.zip.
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
Get-Item "$here\ssx3-recomp.exe", "$here\ssx3-recomp-source.zip", $release | Select-Object Name, Length, @{n = 'Source'; e = { $sha } }
