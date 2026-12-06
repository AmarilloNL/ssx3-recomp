# Updates ssx3-recomp.exe (the setup) to a release, for its Update button: waits for the setup to close,
# puts the ssx3-recomp.exe of the release's Windows zip in its place and starts it, which rebuilds SSX 3.
# On a failure it says why and starts the old setup again.
param(
    [Parameter(Mandatory)][string]$Url,
    [Parameter(Mandatory)][string]$Version,
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Folder,
    [int]$WaitFor
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'  # Windows PowerShell's progress bar slows downloads down a lot
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem, System.Windows.Forms

$rebuild = $false
try {
    if ($WaitFor) { Wait-Process -Id $WaitFor -Timeout 60 -ErrorAction SilentlyContinue }
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    $zip = Join-Path ([IO.Path]::GetTempPath()) "ssx3-recomp-update-$Version.zip"
    $new = "$Exe.new"
    try {
        Invoke-WebRequest $Url -OutFile $zip -UseBasicParsing -UserAgent 'ssx3-recomp'
        $archive = [IO.Compression.ZipFile]::OpenRead($zip)
        try {
            $entry = $archive.GetEntry('ssx3-recomp.exe')
            if (-not $entry) { throw "the download has no ssx3-recomp.exe." }
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $new, $true)
        } finally { $archive.Dispose() }
    } finally { Remove-Item $zip -ErrorAction SilentlyContinue }
    $got = (Get-Item $new).VersionInfo.ProductVersion
    if ([version]$got -ne [version]$Version.TrimStart('v', 'V')) {
        Remove-Item $new
        throw "the download isn't ssx3-recomp.exe $Version."
    }
    Move-Item $new $Exe -Force
    $rebuild = $true
} catch {
    [Windows.Forms.MessageBox]::Show("The update to SSX 3 $Version failed: $($_.Exception.Message)", 'SSX 3') | Out-Null
}
if ($rebuild) { Start-Process $Exe '--rebuild' -WorkingDirectory $Folder }
else { Start-Process $Exe -WorkingDirectory $Folder }
