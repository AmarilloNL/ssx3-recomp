# Run the dev build with the bring-up switches, capture stdout/stderr,
# and kill it after -Seconds. Extra NAME=VALUE pairs override/add env vars.
#   scripts\run-dev.ps1 -Seconds 30 RECOMP_FB_WINDOW=1
param([int]$Seconds = 30, [Parameter(ValueFromRemainingArguments)] [string[]]$Env)

$dir = Join-Path $PSScriptRoot '..\build\Release'
$vars = [ordered]@{
    RECOMP_PB_EXEC        = '1'
    RECOMP_VBLANK         = 'paced'
    RECOMP_TITLE_KEVENTS  = '1'
    RECOMP_WATCHDOG_SECS  = '0'    # >0 dumps state, then ends the process
    SSX3_SAMPLE_SECS      = '10'
    RECOMP_AC97_READY     = '1'
    RECOMP_USB            = '1'
    RECOMP_AUDIO_VOLUME   = '0.02'   # test runs stay quiet
}
foreach ($kv in $Env) { $k, $v = $kv -split '=', 2; $vars[$k] = $v }
foreach ($k in $vars.Keys) { Set-Item "env:$k" $vars[$k] }

Push-Location $dir
try {
    $p = Start-Process .\ssx3.exe -PassThru -NoNewWindow `
        -RedirectStandardOutput out.txt -RedirectStandardError err.txt
    if (-not $p.WaitForExit($Seconds * 1000)) { $p.Kill(); "killed after $Seconds s" }
    else { "exited with $($p.ExitCode)" }
} finally { Pop-Location }
