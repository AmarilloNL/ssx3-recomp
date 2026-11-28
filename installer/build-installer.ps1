# Compiles ssx3-recomp.exe (the setup and, once the game is built, its launcher) with the C#
# compiler that ships with Windows (.NET Framework 4.x).
# It carries this port's source (the committed HEAD), so building the game never downloads the
# port: a release's ssx3-recomp.exe builds exactly that release. The build package and the build
# tools are what the builder downloads (scripts\build-ssx3.ps1).
$here = $PSScriptRoot
$root = Split-Path $here
$csc = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"

$sha = git -C $root rev-parse --short=12 HEAD
if ($LASTEXITCODE) { throw "git rev-parse failed: build this from a git checkout" }
if (git -C $root status --porcelain --untracked-files=no) {
    Write-Warning "Uncommitted changes aren't in the embedded source: it is the commit $sha."
}
$zip = Join-Path $env:TEMP "ssx3-recomp-source.zip"
$id = Join-Path $env:TEMP "ssx3-recomp-source-id.txt"
git -C $root archive --format=zip --prefix=ssx3-recomp/ -o $zip HEAD
if ($LASTEXITCODE) { throw "git archive failed" }
Set-Content $id $sha -Encoding ascii -NoNewline

$icon = if (Test-Path "$here\ssx3.ico") { "/win32icon:$here\ssx3.ico" } else { $null }
$cscArgs = @('/nologo', '/target:winexe', '/optimize+', "/out:$here\ssx3-recomp.exe",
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

# The release zip for RecompLauncher (recomplauncher.json, docs at recomplauncher.com): ssx3-recomp.exe
# and recomplauncher.json at its top. prepare.version is this version, so after an update the
# launcher runs the build again (each release carries new source).
$version = (Get-Item "$here\ssx3-recomp.exe").VersionInfo.ProductVersion
if (Test-Path "$root\recomplauncher.json") {
    $json = [IO.File]::ReadAllText("$root\recomplauncher.json")
    $versionKey = '("version"\s*:\s*")[^"]*(")'  # prepare.version: the file's only "version"
    if ([regex]::Matches($json, $versionKey).Count -ne 1) { throw "recomplauncher.json needs exactly one `"version`" (prepare.version)" }
    $json = [regex]::Replace($json, $versionKey, "`${1}$version`${2}")
    $stage = Join-Path $env:TEMP "ssx3-recomp-release"
    Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory $stage | Out-Null
    Copy-Item "$here\ssx3-recomp.exe" $stage
    [IO.File]::WriteAllText("$stage\recomplauncher.json", $json, (New-Object Text.UTF8Encoding $false))
    $release = "$here\ssx3-recomp-v$version-Windows-x64.zip"
    Remove-Item $release -ErrorAction SilentlyContinue
    Compress-Archive "$stage\*" $release
    Remove-Item $stage -Recurse -Force
    Get-Item "$here\ssx3-recomp.exe", $release | Select-Object Name, Length, @{n = 'Source'; e = { $sha } }
} else {
    Get-Item "$here\ssx3-recomp.exe" | Select-Object Name, Length, @{n = 'Source'; e = { $sha } }
}
