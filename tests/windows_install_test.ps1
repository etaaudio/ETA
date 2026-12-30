# Installs, updates and removes ETA for real with the two installers in dist/, and compares each exit code with what is there afterwards:
#   pwsh tests/windows_install_test.ps1      after packaging/windows-setup.sh, as administrator
# Only on GitHub's runners: the machine is thrown away afterwards.
# SPDX-License-Identifier: MIT
$ErrorActionPreference = 'Stop'
if (-not $env:GITHUB_ACTIONS) { throw 'This installs and removes ETA on this PC and changes its test signing: only for a machine that is thrown away.' }
$root = Split-Path -Parent $PSScriptRoot
$version = (Get-Content (Join-Path $root 'VERSION')).Trim()
$dest = "$env:ProgramFiles\ETA"
$log = Join-Path ([IO.Path]::GetTempPath()) 'eta-setup.log'
$cert = (Get-PfxCertificate "$root\dist\eta-windows-$version-tester-driver\driver\package.cer").Thumbprint
$fails = 0

# <program> [<options>]: its exit code. After 3 minutes it is stopped, with all it started
function Run($file, $options) {
    if (-not (Test-Path $file)) { return "none, there is no $file" }
    Remove-Item $log -ErrorAction SilentlyContinue
    $p = Start-Process $file "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG=`"$log`" $options" -PassThru
    $null = $p.Handle   # without it there is no ExitCode later
    if ($p.WaitForExit(180000)) { return $p.ExitCode }
    Write-Host "still running after 3 minutes: $((Get-Process | Where-Object Name -Match '^(eta|unins|_unins|powershell|pnputil|drvinst|rundll32)').Name -join ', ')"
    $p.Kill($true)
    'none, stopped after 3 minutes'
}

# What of ETA is on this PC. The files are 'files' if they are all those of <the zip's folder>, else 'other files'
function There($zip) {
    if (Test-Path "$env:ProgramData\ETA Setup\unins000.exe") { 'uninstaller' }
    if ((Test-Path $dest) -and -not (Test-Path "$dest\*")) { 'empty folder' }
    elseif (Test-Path $dest) {
        $other = Get-ChildItem $zip -Recurse -File | Where-Object { $f = Join-Path $dest $_.FullName.Substring($zip.Length); -not (Test-Path $f) -or (Get-FileHash $f).Hash -ne (Get-FileHash $_).Hash }
        if ($other) { 'other files' } else { 'files' }
    }
    if (Test-Path 'HKLM:\SOFTWARE\ASIO\ETA Direct') { 'ETA Direct' }
    if (Get-ScheduledTask -TaskName 'ETA sender' -ErrorAction SilentlyContinue) { 'task' }
    # one that ends at once doesn't count
    if (Get-Process eta-send -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$dest\*" -and (Get-Date) - $_.StartTime -gt [TimeSpan]::FromSeconds(3) }) { 'sender runs' }
    if (Test-Path "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\ETA Player.lnk") { 'Start menu' }
    if (([Environment]::GetEnvironmentVariable('Path', 'Machine') -split ';') -contains $dest) { 'PATH' }
    if ((Test-Path "Cert:\LocalMachine\Root\$cert") -or (Test-Path "Cert:\LocalMachine\TrustedPublisher\$cert")) { 'certificate' }
    foreach ($d in Get-PnpDevice | Where-Object { $_.HardwareID -contains 'ROOT\ETA' }) {
        if ((Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName DEVPKEY_Device_DriverInfPath).Data) { 'device' } else { 'device without a driver' }
    }
    if ((pnputil /enum-drivers) -match 'simpleaudiosample\.inf') { 'driver' }
}

# <what> <exit code> <the one it should be> <what should be there, a pattern> [<the zip's folder>]. Waits, as Windows starts the task in its own time
function Expect($what, $code, $want, $pattern, $zip = $normal) {
    for ($i = 0; ($there = (There $zip) -join ', ') -notmatch "^$pattern$" -and $i -lt 20; $i++) { Start-Sleep 1 }
    if ($code -eq $want -and $there -match "^$pattern$") { return Write-Host "ok: $what (exit code $code; there: $there)" }
    $script:fails++; $script:failed = $zip
    Write-Host "FAIL: $what`n    exit code: $code, not $want`n    there:     $there`n    not:       $pattern"
    if (Test-Path $log) { Write-Host '    the end of its log:'; Get-Content $log -Tail 40 | ForEach-Object { Write-Host "      $_" } }
    Get-ScheduledTaskInfo -TaskName 'ETA sender' -ErrorAction SilentlyContinue | Format-List LastRunTime, LastTaskResult, NumberOfMissedRuns | Out-String | Write-Host
}
function Test-Signing { [bool]((bcdedit /enum '{current}') -match 'testsigning\s+Yes') }

$normal, $tester = "$root\dist\eta-windows-$version", "$root\dist\eta-windows-$version-tester-driver"
$setup, $testerSetup = "$root\dist\ETA-$version-windows-setup.exe", "$root\dist\ETA-$version-windows-setup-tester-driver.exe"
$uninstall = "$env:ProgramData\ETA Setup\unins000.exe"
$whole = 'ETA Direct, task, sender runs, Start menu, PATH'
$signing = Test-Signing
$build = [Environment]::OSVersion.Version.Build
Write-Host "Windows build $build, test signing $(if ($signing) { 'on' } else { 'off' })"

try {
    Expect 'before: nothing of ETA' 0 0 ''
    Expect 'install.ps1 stops: no such network adapter' (Run $setup '/IFACE="No such adapter"') 101 'uninstaller'   # and no folder of ETA
    Expect 'installed' (Run $setup) 0 "uninstaller, files, $whole"

    $suggest = "$dest\Add-ons\eta-suggest"   # what picks the songs of Mix: it starts, and is the version that it should be
    $says = & "$suggest\eta-suggest.exe" version | Out-String
    if ($says -notlike "*`"$((Get-Content "$suggest\version").Trim())`"*") { Write-Host "FAIL: the suggestions add-on doesn't start, or is another version: $says"; $fails++ }

    # A file that differs, as after an update to come, and the sender's process show whether anything was touched
    Add-Content "$dest\LICENSE" 'another version'
    $tui = Start-Process "$dest\eta-tui.exe" -WindowStyle Hidden -PassThru
    $sender = (Get-Process eta-send -ErrorAction SilentlyContinue).Id
    Start-Sleep 3
    if ($tui.HasExited) { Write-Host "FAIL: eta-tui doesn't stay open here (exit code $($tui.ExitCode))"; $fails++ }
    Expect 'eta-tui is open: nothing changed' (Run $setup) 102 "uninstaller, other files, $whole"
    if (-not $sender -or "$sender" -ne "$((Get-Process eta-send -ErrorAction SilentlyContinue).Id)") { Write-Host 'FAIL: eta-tui is open: the sender was stopped'; $fails++ }
    if (-not $tui.HasExited) { $tui.Kill(); $tui.WaitForExit() }
    $mine = "$env:LOCALAPPDATA\ETA\Add-ons\eta-filter\version"   # an update leaves the user's own add-ons alone, and brings ETA's back
    New-Item -ItemType Directory -Force (Split-Path $mine) | Out-Null; Set-Content $mine 'the user''s own'
    Set-Content "$dest\Add-ons\eta-filter\version" 'another version'
    Expect 'eta-tui is closed: updated' (Run $setup) 0 "uninstaller, files, $whole"
    if ((Get-Content $mine) -ne 'the user''s own') { Write-Host "FAIL: an update changed the user's own add-on"; $fails++ }
    Expect 'removed' (Run $uninstall) 0 ''

    # The one with the driver. install.ps1 goes by what bcdedit says, so off can be tried without a restart
    if ($signing) { bcdedit /set testsigning off | Out-Null }
    Expect 'with the driver, test signing off: all but the driver' (Run $testerSetup) 0 "uninstaller, files, $whole" $tester
    if ($signing) {
        bcdedit /set testsigning on | Out-Null
        if ($build -ge 22000) { Expect 'with the driver' (Run $testerSetup) 0 "uninstaller, files, $whole, certificate, device, driver" $tester }
        else { Expect 'with the driver, on a Windows before 11: all but the driver' (Run $testerSetup) 0 "uninstaller, files, $whole" $tester }
    }
    Expect 'removed, with the driver and its certificate' (Run $uninstall) 0 '' $tester
    if ((Test-Signing) -ne $signing) { Write-Host 'FAIL: removing it changed test signing'; $fails++ }
} catch { Write-Host "FAIL: $_ $($_.InvocationInfo.PositionMessage)"; $fails++ }

if (-not $fails) { exit 0 }
Write-Host "windows_install_test: $fails failed"
if ($failed) {   # the setup hides install.ps1's window: what it says when run by hand
    $p = Start-Process powershell "-NoProfile -ExecutionPolicy Bypass -File `"$failed\install.ps1`"" -PassThru -NoNewWindow
    if (-not $p.WaitForExit(180000)) { $p.Kill($true) }
}
exit 1
