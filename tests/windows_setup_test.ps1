# What the Windows installers say and do when something fails:  pwsh tests/windows_setup_test.ps1
# get-eta.ps1 with a made-up download and setup. On Linux also install.ps1 with made-up Windows commands; on Windows with
# Inno Setup 6, and without ETA, the exit codes of the real setup around an install.ps1 that only ends with a code.
# SPDX-License-Identifier: MIT
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$T = Join-Path ([IO.Path]::GetTempPath()) "eta-test-$PID"
New-Item -ItemType Directory $T | Out-Null
$fails = 0
function Check($what, $ok, $got) { if ($ok) { Write-Output "ok: $what" } else { Write-Output "FAIL: $what"; $got | ForEach-Object { Write-Output "    $_" }; $script:fails++ } }
# <script>: its text without the check for an administrator, with $build for this Windows' own, and run by anna
function Source($file) { (Get-Content -Raw (Join-Path $root $file)) -replace '\(\[Security\.Principal\.WindowsPrincipal\][\s\S]*?::Administrator\)', '$true' -replace '\[Environment\]::OSVersion\.Version\.Build', '$build' -replace '\[Security\.Principal\.WindowsIdentity\]::GetCurrent\(\)\.Name', "'PC\anna'" }

$getEta = [scriptblock]::Create((Source 'packaging/get-eta.ps1'))
# <exit code of the setup> [<programs that run>]: what get-eta.ps1 says
function Get-Eta($code, $running = @()) {
    function Write-Host($text) { $said.Add("$text") }
    function Get-Process($name) { $name | Where-Object { $_ -in $running } }
    function Get-ItemProperty { }
    function Invoke-RestMethod { @{ tag_name = 'v9.9.9' } }
    function Invoke-WebRequest($uri, $OutFile) { if ($OutFile) { Set-Content $OutFile x } else { @{ Content = "$('0' * 64)  ETA-9.9.9-windows-setup.exe" } } }
    function Get-FileHash { @{ Hash = '0' * 64 } }
    # the setup, and what it opens and leaves running (ETA Player, from its last page): a program that ends after 8 seconds
    function Start-Process($file, [switch]$Wait, [switch]$PassThru) {
        $run = if ($IsWindows) { 'cmd.exe', "/c start `"`" /b ping -n 9 127.0.0.1 >nul & exit $code" } else { 'sh', "-c `"sleep 8 & exit $code`"" }
        Microsoft.PowerShell.Management\Start-Process $run[0] $run[1] -Wait:$Wait -PassThru:$PassThru
    }
    $said = [Collections.Generic.List[string]]::new()
    $was = $env:TEMP, $env:PROCESSOR_ARCHITECTURE, $env:ETA_VERSION, $env:ETA_DRIVER
    $env:TEMP, $env:PROCESSOR_ARCHITECTURE, $env:ETA_VERSION, $env:ETA_DRIVER = $T, 'AMD64', $null, $null
    try { & $getEta } finally { $env:TEMP, $env:PROCESSOR_ARCHITECTURE, $env:ETA_VERSION, $env:ETA_DRIVER = $was }
    $said
}
$time = [Diagnostics.Stopwatch]::StartNew()
$said = @(Get-Eta 0)
Check 'get-eta.ps1 waits for the setup, not for the ETA Player it opened' ($time.Elapsed.TotalSeconds -lt 6) "$($time.Elapsed.TotalSeconds) s"
foreach ($c in @(0, 'ETA is installed\.'), @(101, 'stopped before the end'), @(102, 'eta-tui.* is open'), @(2, 'cancelled'), @(5, 'cancelled'), @(1, 'code 1\.')) {
    $said = @(Get-Eta $c[0])
    Check "get-eta.ps1, setup ends with $($c[0])" ($said[-1] -match $c[1] -and ($c[0] -eq 0 -or -not ($said -match 'is installed'))) $said
}
$said = @(Get-Eta 0 'eta-tui')
Check 'get-eta.ps1 with eta-tui open: says so and downloads nothing' ($said.Count -eq 1 -and $said[0] -match 'eta-tui.* is open') $said

if (-not $IsWindows) {
    $zip = Join-Path $T 'zip'; New-Item -ItemType Directory (Join-Path $zip 'driver') | Out-Null
    Set-Content (Join-Path $zip 'driver/package.cer') x
    Set-Content (Join-Path $zip 'install.ps1') (Source 'packaging/windows/install.ps1')
    Add-Type 'namespace Eta { public class Session { public static bool WTSQuerySessionInformationW(System.IntPtr a, int b, int c, ref System.IntPtr d, ref int e) { return false; } } }'
    # <exit code of eta-driver.exe> [<build of Windows>]: install.ps1's own (1: it stopped with an error), whether it ran eta-driver.exe, which notes it, and whether it started eta-send again
    function Install($code, $build = 22000) {
        Remove-Item "$T/ran" -ErrorAction SilentlyContinue
        foreach ($p in 'eta-send.exe', 'eta-driver.exe') { Set-Content (Join-Path $zip $p) "#!/bin/sh`necho $p >> '$T/ran'`nexit $code"; chmod +x (Join-Path $zip $p) }
        foreach ($f in 'Add-Type', 'Write-Host', 'Get-Process', 'Stop-Process', 'Wait-Process', 'Start-Sleep', 'Stop-ScheduledTask', 'Get-ScheduledTask', 'Unregister-ScheduledTask', 'Get-PnpDevice', 'pnputil', 'Get-ItemProperty', 'Set-ItemProperty',
            'Import-Certificate', 'New-ScheduledTaskAction', 'New-ScheduledTaskTrigger', 'New-ScheduledTaskPrincipal', 'New-ScheduledTaskSettingsSet', 'Register-ScheduledTask') { Set-Item "function:$f" { } }
        function bcdedit { 'testsigning             Yes' }
        function New-Item { if ($args -contains 'Directory') { mkdir -p $args[-1].Replace('\', '/') } }
        function New-Object { $o = [pscustomobject]@{ Thumbprint = 'x'; TargetPath = ''; WorkingDirectory = ''; Description = '' }
            $o | Add-Member ScriptMethod CreateShortcut { $this }; $o | Add-Member ScriptMethod Save { }; $o }
        function Start-ScheduledTask { $did.Add('started') }
        $did = [Collections.Generic.List[string]]::new(); $global:LASTEXITCODE = 0
        $env:ProgramFiles, $env:ProgramData = $T, $T
        try { & (Join-Path $zip 'install.ps1') | Out-Null; $end = $LASTEXITCODE } catch { $end = 1; $script:why = "$_" }
        "$end, driver $(if ((Get-Content "$T/ran" -ErrorAction SilentlyContinue) -contains 'eta-driver.exe') { 'tried' } else { 'left out' }), eta-send $(if ($did) { 'started' } else { 'stopped' })"
    }
    foreach ($c in @(0, '0, driver tried, eta-send started'), @(3, '3, driver tried, eta-send started'), @(1, '1, driver tried, eta-send started')) {
        $got = Install $c[0]; Check "install.ps1, eta-driver.exe ends with $($c[0]): $($c[1])" ($got -eq $c[1]) $got, $why
    }
    $got = Install 1 19045; Check 'install.ps1, Windows 10: leaves the driver out' ($got -eq '0, driver left out, eta-send started') $got, $why
    Check 'install.ps1 says that it was the driver' ($why -match 'Speakers \(ETA\) could not be installed') $why

    Set-Content "$T/uninstall.ps1" (Source 'packaging/windows/uninstall.ps1')
    # <exit code of eta-driver.exe remove, which notes that it ran>: what uninstall.ps1 says
    function Uninstall($code) {
        Remove-Item -Recurse "$T/ran", "$T/ETA" -ErrorAction SilentlyContinue
        mkdir "$T/ETA"; Set-Content "$T/ETA/eta-driver.exe" "#!/bin/sh`necho `"`$*`" >> '$T/ran'`nexit $code"; chmod +x "$T/ETA/eta-driver.exe"
        foreach ($f in 'Get-Process', 'Stop-Process', 'Wait-Process', 'Stop-ScheduledTask', 'Unregister-ScheduledTask', 'Get-ItemProperty', 'Remove-ItemProperty') { Set-Item "function:$f" { } }
        function Write-Host($text) { $said.Add("$text") }
        function pnputil { 'Published Name:     oem7.inf', 'Original Name:      simpleaudiosample.inf'; $global:LASTEXITCODE = 0 }
        $said = [Collections.Generic.List[string]]::new()
        $env:ProgramFiles, $env:ProgramData, $env:LOCALAPPDATA, $env:TEMP = $T, $T, $T, $T
        Push-Location; & "$T/uninstall.ps1"; Pop-Location
        $said
    }
    foreach ($c in @(0, '^ETA removed\.$'), @(3, '^ETA removed\. Restart Windows'), @(1, 'Speakers \(ETA\) is still installed.*with 1')) {
        $said = @(Uninstall $c[0]); $ran = Get-Content "$T/ran" -ErrorAction SilentlyContinue
        Check "uninstall.ps1, eta-driver.exe ends with $($c[0]): says so" ($ran -eq 'remove' -and @($said -match $c[1]).Count -eq 1) $said, "eta-driver.exe $(if ($ran) { "was asked: $ran" } else { 'never ran' })"
    }
}

$iscc = 'C:\Program Files (x86)\Inno Setup 6\ISCC.exe'
if ($IsWindows -and (Test-Path $iscc) -and -not (Test-Path "$env:ProgramFiles\ETA")) {
    $zip = Join-Path $T 'payload'; New-Item -ItemType Directory $zip | Out-Null
    Copy-Item (Join-Path $root 'LICENSE') $zip
    # It notes the code it ends with: one that never ran, or got no code (78), would pass for one that ends with 0.
    # 77: it got the module paths of PowerShell 7, which runs this, and Windows PowerShell can't load what is there
    Set-Content (Join-Path $zip 'install.ps1') 'param($Interface) if ($env:PSModulePath -match "\\PowerShell\\7\\") { exit 77 }; if (-not $env:ETA_TEST_CODE) { exit 78 }; Add-Content $env:ETA_TEST_RAN $env:ETA_TEST_CODE; exit [int]$env:ETA_TEST_CODE'
    $env:ETA_TEST_RAN = Join-Path $T 'ran'
    & $iscc /Q "/DPayload=$zip" "/O$T" /Fsetup (Join-Path $root 'packaging\windows\eta-setup.iss')
    if ($LASTEXITCODE) { throw 'ISCC failed' }
    foreach ($c in @(0, 0), @(1, 101), @(2, 102), @(3, 0)) {
        $env:ETA_TEST_CODE = $c[0]; Remove-Item $env:ETA_TEST_RAN -ErrorAction SilentlyContinue
        $p = Start-Process (Join-Path $T 'setup.exe') '/VERYSILENT', '/SUPPRESSMSGBOXES' -Wait -PassThru
        $ran = @(Get-Content $env:ETA_TEST_RAN -ErrorAction SilentlyContinue) -join ', '
        Check "the setup, install.ps1 ends with $($c[0]): $($c[1])" ($p.ExitCode -eq $c[1] -and $ran -eq "$($c[0])") "the setup ended with $($p.ExitCode), install.ps1 $(if ($ran) { "with $ran" } else { 'never ran, or without its code' })"
        Check '  and it makes no folder of ETA itself' (-not (Test-Path "$env:ProgramFiles\ETA")) (Get-ChildItem "$env:ProgramFiles\ETA" -ErrorAction SilentlyContinue)
    }
    Start-Process "$env:ProgramData\ETA Setup\unins000.exe" '/VERYSILENT', '/SUPPRESSMSGBOXES' -Wait
} elseif ($IsWindows -and $env:GITHUB_ACTIONS) { Check 'the real setup was tested' $false 'Inno Setup is missing, or ETA is still installed from the test before' }
Remove-Item -Recurse -Force $T
if ($fails) { Write-Output "windows_setup_test: $fails failed"; exit 1 }
