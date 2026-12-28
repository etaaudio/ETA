# get-eta.ps1: install ETA on Windows with one command, in an administrator PowerShell:
#   irm https://raw.githubusercontent.com/etaaudio/ETA/main/packaging/get-eta.ps1 | iex
# Downloads the latest release's ETA-<version>-windows-setup.exe, checks its SHA-256 against the
# release's SHA256SUMS and runs it.
# Running it again updates ETA and keeps its settings.
# $env:ETA_DRIVER = '1' first takes the setup with the Speakers (ETA) driver, for testers: it needs Windows 11 in test mode.
# A PC that has that driver gets it anyway.
# $env:ETA_VERSION = '0.3.4' first picks a version. Run through iex, so it returns, never exits.
& {
    $ErrorActionPreference = 'Stop'
    $ProgressPreference = 'SilentlyContinue'   # Invoke-WebRequest's progress bar slows downloads a lot
    function Stop-Eta($why) { Write-Host "get-eta: $why" -ForegroundColor Red }
    $tui = 'ETA was not installed or updated, because eta-tui, its status screen in a terminal window, is open. Close it, then run this again.'

    $admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
        [Security.Principal.WindowsBuiltInRole]::Administrator)
    if (-not $admin) { return Stop-Eta 'run it in an administrator PowerShell (right-click Start > Terminal (Admin)).' }
    if (Get-Process eta-tui -ErrorAction SilentlyContinue) { return Stop-Eta $tui }   # setups up to 2.3.0 end with 0 after refusing it
    if ($env:PROCESSOR_ARCHITECTURE -ne 'AMD64') { return Stop-Eta "ETA for Windows is for 64-bit Intel and AMD PCs only (this is $env:PROCESSOR_ARCHITECTURE)." }

    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $repo = 'https://github.com/etaaudio/ETA/releases'
    try {
        if ($env:ETA_VERSION) { $tag = 'v' + ($env:ETA_VERSION -replace '^v', '') }
        else { $tag = (Invoke-RestMethod 'https://api.github.com/repos/etaaudio/ETA/releases/latest' -UseBasicParsing).tag_name }
    } catch { return Stop-Eta "couldn't reach GitHub to find the latest release: $($_.Exception.Message)" }
    $ver = $tag -replace '^v', ''
    $exe = "ETA-$ver-windows-setup.exe"
    $dir = Join-Path $env:TEMP "eta-$ver"
    New-Item -ItemType Directory -Force $dir | Out-Null

    Write-Host "Downloading ETA $ver for Windows..."
    try {
        $sums = (Invoke-WebRequest "$repo/download/$tag/SHA256SUMS" -UseBasicParsing).Content
        if ($sums -is [byte[]]) { $sums = [Text.Encoding]::ASCII.GetString($sums) }
        $tester = "ETA-$ver-windows-setup-tester-driver.exe"
        $has = (Get-ItemProperty 'HKLM:\SOFTWARE\ETA' -Name DriverCert -ErrorAction SilentlyContinue).DriverCert   # install.ps1 sets it with the driver
        if (($env:ETA_DRIVER -or $has) -and $sums -match [regex]::Escape($tester)) { $exe = $tester }   # releases up to 2.0.3 have one setup, with the driver
        $path = Join-Path $dir $exe
        Invoke-WebRequest "$repo/download/$tag/$exe" -OutFile $path -UseBasicParsing
    } catch { return Stop-Eta "download failed: $($_.Exception.Message)" }

    # Fail closed: no checksum line for the file, or a different hash, and nothing runs.
    $want = $null
    foreach ($line in $sums -split "`n") {
        if ($line -match "^([0-9a-fA-F]{64})\s+\*?$([regex]::Escape($exe))\s*$") { $want = $Matches[1]; break }
    }
    if (-not $want) { Remove-Item $path; return Stop-Eta "SHA256SUMS for $tag has no line for $exe, so it can't be checked. Nothing was installed." }
    $got = (Get-FileHash $path -Algorithm SHA256).Hash
    if ($got -ne $want.ToUpper()) { Remove-Item $path; return Stop-Eta "$exe doesn't match SHA256SUMS (download damaged or changed). Nothing was installed." }
    Write-Host "SHA-256 checked. Starting the setup..." -ForegroundColor Green

    $p = Start-Process $path -PassThru
    $null = $p.Handle   # without it there is no ExitCode later
    $p.WaitForExit()   # -Wait would wait for an ETA Player opened from the last page too
    switch ($p.ExitCode) {   # eta-setup.iss lists them
        0 { Write-Host 'ETA is installed. Open ETA Player from the Start menu.' -ForegroundColor Green }
        102 { Stop-Eta $tui }
        101 { Stop-Eta 'the setup stopped before the end: ETA was not installed or updated, or only in part. The message in its window said what to do.' }
        { $_ -in 2, 5 } { Stop-Eta 'the setup was cancelled. ETA was not installed or updated.' }
        default { Stop-Eta "the setup ended with code $_. ETA was not installed or updated." }
    }
}
