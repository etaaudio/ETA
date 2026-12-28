# Runs tests side by side in a Linux on a Windows PC (WSL), and fails unless each one of them said how it ended:
#   powershell -ExecutionPolicy Bypass -File tests\wsl.ps1 <distribution> <file with a command on each line>   Without any it tests itself, on Linux.
# The commands go there in a file: on a command line Windows takes their quotation marks away, and what is left can end well.
# On half the processors and at low priority, as somebody may be listening to music on that PC; that is a test too.
# SPDX-License-Identifier: MIT
param([string]$linux, [string]$list)
$ErrorActionPreference = 'Stop'
$env:WSL_UTF8 = '1'

function there($path) { if ($path -match '^([A-Za-z]):(.*)$') { '/mnt/' + $Matches[1].ToLower() + $Matches[2].Replace('\', '/') } else { $path } }

function run($linux, $commands) {   # what they said, and last whether all passed
    $n = $commands.Count + 1
    $f = [IO.Path]::GetTempFileName()
    [IO.File]::WriteAllText($f, ((@('[ "$(nice)" -ge 15 ] && [ $(($(nproc) * 2)) -le "$(nproc --all)" ]   # low priority, half the processors') + $commands) -join "`n"))
    $half = [math]::Floor([Environment]::ProcessorCount / 2) - 1
    $out = @(wsl.exe -d $linux -u root -- nice -n 15 taskset -c "0-$half" sh (there "$PSScriptRoot/together.sh") -f (there $f))
    $ok = $LASTEXITCODE -eq 0 -and $out -contains "all $n passed"
    Remove-Item $f
    $out
    if (-not $ok) { "FAILED: not all of the $n answered that they passed" }
    $ok
}

if (-not $linux) {   # on Linux, with a stand-in for Windows' way there
    if (-not (Get-Command nice, taskset -ErrorAction SilentlyContinue)) { 'its own test needs Linux'; exit 1 }
    $bad = 0
    function expect($want, $says, $commands) {
        $out = @(run 'stand-in' $commands)
        if ($out[-1] -eq $want -and ($out -join "`n").Contains($says)) { "ok   $says" } else { "FAIL $says"; $out; $script:bad = 1 }
    }
    function start_at($first, $a) { $a = @($a[[array]::IndexOf($a, $first)..($a.Count - 1)]); & $a[0] $a[1..($a.Count - 1)] }
    function wsl.exe { start_at 'nice' $args }
    expect $true 'all 3 passed' @('[ "$(echo "a  b")" = "a  b" ]', 'true')
    expect $false 'FAILED (3): exit 3' @('true', 'exit 3')
    function wsl.exe { start_at 'sh' $args }   # without the limits
    expect $false 'half the processors' @('true')
    function wsl.exe { 'apt'; $global:LASTEXITCODE = 0 }   # ends well, but the answers are lost
    expect $false 'FAILED: not all of the 2 answered' @('true')
    exit $bad
}
$out = @(run $linux @(Get-Content $list | Where-Object { $_.Trim() }))
$out | Select-Object -SkipLast 1
exit [int](-not $out[-1])
