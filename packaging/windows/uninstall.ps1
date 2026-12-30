# ETA for Windows: remove everything install.ps1 added. SPDX-License-Identifier: MIT
# Run in an administrator PowerShell:  powershell -ExecutionPolicy Bypass -File "C:\Program Files\ETA\uninstall.ps1"
# Test signing is left as it is (another driver may need it); it says how to turn it off. eta-setup.exe offers to.
$ErrorActionPreference = 'Continue'
$dest = Join-Path $env:ProgramFiles 'ETA'
$task = 'ETA sender'

if (-not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'Run this from an administrator PowerShell.'
}
Write-Host 'stopping eta-send'
Stop-ScheduledTask -TaskName $task -ErrorAction SilentlyContinue
Unregister-ScheduledTask -TaskName $task -Confirm:$false -ErrorAction SilentlyContinue
Get-Process eta-send, eta-tui, eta-player -ErrorAction SilentlyContinue | Stop-Process -Force
Get-Process eta-meta -ErrorAction SilentlyContinue | Wait-Process -Timeout 60 -ErrorAction SilentlyContinue   # Tidy Up's engine: it ends by itself then, but may still be moving a file
Remove-Item -Force (Join-Path $env:ProgramData 'Microsoft\Windows\Start Menu\Programs\ETA Player.lnk') -ErrorAction SilentlyContinue
# ETA Player's "Keep in notification area" (this account's; other accounts' entries just find no file)
Remove-ItemProperty -Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name 'ETA Player' -ErrorAction SilentlyContinue

Write-Host 'removing Speakers (ETA) and its driver package'
& (Join-Path $dest 'eta-driver.exe') remove
$driver = $LASTEXITCODE   # said at the end; pnputil, below, sets it anew
# Driver store entries whose original name is ours
$cur = $null
foreach ($line in (pnputil /enum-drivers)) {
    if ($line -match '^\s*Published Name\s*:\s*(\S+)') { $cur = $Matches[1] }
    elseif ($line -match '^\s*Original Name\s*:\s*simpleaudiosample\.inf' -and $cur) { pnputil /delete-driver $cur /uninstall /force | Out-Null }
}

Remove-Item -Recurse -Force 'HKLM:\SOFTWARE\ASIO\ETA Direct', 'HKLM:\SOFTWARE\Classes\CLSID\{23B1984D-9BF0-4401-B781-B99047AD125D}' -ErrorAction SilentlyContinue   # ETA Direct
Remove-Item -Recurse -Force 'HKLM:\SOFTWARE\Classes\CLSID\{2E943831-5106-43A6-9038-58D7650886F2}' -ErrorAction SilentlyContinue   # the ETA tab
Write-Host 'removing the driver certificate'
$added = (Get-ItemProperty -Path 'HKLM:\SOFTWARE\ETA' -Name DriverCert -ErrorAction SilentlyContinue).DriverCert   # what install.ps1 added
$thumbs = @($added)
$cer = Join-Path $dest 'driver\package.cer'
if (Test-Path $cer) { $thumbs += (New-Object Security.Cryptography.X509Certificates.X509Certificate2 $cer).Thumbprint }
foreach ($thumb in ($thumbs | Where-Object { $_ } | Sort-Object -Unique)) {
    foreach ($store in 'Root', 'TrustedPublisher') { Remove-Item "Cert:\LocalMachine\$store\$thumb" -ErrorAction SilentlyContinue }
}
Remove-Item -Recurse -Force 'HKLM:\SOFTWARE\ETA' -ErrorAction SilentlyContinue

Write-Host 'removing the folder from PATH and deleting it'
$path = [Environment]::GetEnvironmentVariable('Path', 'Machine')
[Environment]::SetEnvironmentVariable('Path', (($path -split ';') | Where-Object { $_ -and $_ -ne $dest }) -join ';', 'Machine')
Set-Location $env:TEMP
Remove-Item -Recurse -Force $dest, "$dest.update.*"   # the second: an update that didn't end
Remove-Item -Force (Join-Path $env:LOCALAPPDATA 'ETA\eta-send.sock'), (Join-Path $env:LOCALAPPDATA 'ETA\direct.ring'), (Join-Path $env:LOCALAPPDATA 'ETA\playlist.txt') -ErrorAction SilentlyContinue
Remove-Item -Recurse -Force (Join-Path $env:LOCALAPPDATA 'ETA\decoded') -ErrorAction SilentlyContinue
if ($driver -eq 3) { Write-Host 'ETA removed. Restart Windows to finish: Speakers (ETA) is gone after the restart.' }
elseif ($driver) { Write-Host "ETA removed, but Speakers (ETA) is still installed (eta-driver.exe ended with $driver). To remove it: Device Manager > Sound, video and game controllers > ETA." }
else { Write-Host 'ETA removed.' }
if ($added -and (bcdedit /enum '{current}') -match 'testsigning\s+Yes') {
    Write-Host 'Test signing is still on, which lets any test-signed driver load. Unless another driver needs it:'
    Write-Host '  bcdedit /set testsigning off   then restart, and turn Secure Boot back on in your firmware settings.'
}
