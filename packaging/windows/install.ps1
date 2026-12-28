# ETA for Windows: install or update. SPDX-License-Identifier: MIT
# Run in an administrator PowerShell from the unzipped folder:
#   powershell -ExecutionPolicy Bypass -File install.ps1
# It uses the network Windows uses, or another one where the receiver answers; ETA Player's Network menu changes that.
# -Interface "Ethernet 2": always this adapter (eta-send.exe --list-interfaces lists them).
# Installs to C:\Program Files\ETA, adds ETA Direct (ASIO), and starts eta-send at logon.
# Speakers (ETA) comes only with the tester-driver zip, on Windows 11 and with test signing on: its driver is test-signed until it is attestation-signed.
param([string]$Interface = 'auto')
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$dest = Join-Path $env:ProgramFiles 'ETA'
$task = 'ETA sender'

if (-not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'Run this from an administrator PowerShell.'
}
# The driver is test-signed until it is attestation- or WHQL-signed: without test signing, ETA Direct only.
# The normal zip has no driver, and leaves one that is installed as it is.
$tester = Test-Path (Join-Path $here 'driver\package.cer')
$win11 = [Environment]::OSVersion.Version.Build -ge 22000   # what the driver's .inf asks for; eta-setup.iss says it first
$speaker = $tester -and $win11 -and ((bcdedit /enum '{current}') -match 'testsigning\s+Yes')
if ($tester -and -not $win11) { Write-Host 'Speakers (ETA) needs Windows 11: installing ETA Direct (ASIO) only, without it.' }
elseif ($tester -and -not $speaker) {
    Write-Host 'Test signing is off: installing ETA Direct (ASIO) only, without Speakers (ETA).'
    Write-Host 'For Speakers (ETA): make a restore point, turn Secure Boot off, bcdedit /set testsigning on, restart, and run this again.'
}
# The interface must exist (eta-send would exit straight away otherwise).
$ifs = & (Join-Path $here 'eta-send.exe') --list-interfaces 2>&1 | Out-String
if ($Interface -ne 'auto' -and $ifs -notmatch [regex]::Escape($Interface)) { Write-Host $ifs; throw "No interface named '$Interface'." }

# Windows can't replace a running eta-tui.exe: stop before touching anything.
if (Get-Process eta-tui -ErrorAction SilentlyContinue) {
    Write-Host 'Close eta-tui first, then run this again.' -ForegroundColor Red
    exit 2   # eta-setup.iss says the same in its own window
}
$startMenu = Join-Path $env:ProgramData 'Microsoft\Windows\Start Menu\Programs\ETA Player.lnk'

Write-Host '1/5 stopping an older copy'
Stop-ScheduledTask -TaskName $task -ErrorAction SilentlyContinue
Get-Process eta-send -ErrorAction SilentlyContinue | Stop-Process -Force
Get-Process eta-player -ErrorAction SilentlyContinue | Stop-Process -Force   # it keeps its playlist on disk
Get-Process eta-meta -ErrorAction SilentlyContinue | Wait-Process -Timeout 60 -ErrorAction SilentlyContinue   # Tidy Up's engine: it ends by itself then, but may still be moving a file
Start-Sleep 1

Write-Host "2/5 copying to $dest"
New-Item -ItemType Directory -Force -Path $dest | Out-Null
# A DLL in use (the ETA tab while Sound settings are open, ETA Direct in a DAW) can't be overwritten
# but can be renamed: move it aside so the copy goes through, and clear what's left from last time.
Get-ChildItem $dest -Filter '*.old' -ErrorAction SilentlyContinue | Remove-Item -Force -ErrorAction SilentlyContinue
foreach ($f in Get-ChildItem $dest -Filter '*.dll' -ErrorAction SilentlyContinue) {
    try { Remove-Item $f.FullName -Force -ErrorAction Stop } catch { Rename-Item $f.FullName "$($f.Name).$([guid]::NewGuid().ToString('N')).old" }
}
Copy-Item -Recurse -Force (Join-Path $here '*') $dest

Write-Host "3/5 adding ETA Direct$(if ($speaker) { ' and Speakers (ETA)' })"
# A pre-rename WaveField build uses the same driver: its device would keep ETA's from starting (code 10).
Get-ScheduledTask -TaskName 'WaveField sender' -ErrorAction SilentlyContinue | Unregister-ScheduledTask -Confirm:$false
Get-Process wft-send -ErrorAction SilentlyContinue | Stop-Process -Force
$old = Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object { $_.HardwareID -contains 'ROOT\WaveField' }
foreach ($d in $old) { pnputil /remove-device $d.InstanceId | Out-Null }
if ($old) { Write-Host '    removed an older WaveField device: restart Windows to finish' }
if ($speaker) {
    $cer = Join-Path $dest 'driver\package.cer'
    # Each build's test certificate is a machine-wide trusted root: trust only the current one.
    # HKLM\SOFTWARE\ETA DriverCert names what we added, so an update or uninstall can take it out.
    $reg = 'HKLM:\SOFTWARE\ETA'
    $thumb = (New-Object Security.Cryptography.X509Certificates.X509Certificate2 $cer).Thumbprint
    $prev = (Get-ItemProperty -Path $reg -Name DriverCert -ErrorAction SilentlyContinue).DriverCert
    if ($prev -and $prev -ne $thumb) {
        foreach ($store in 'Root', 'TrustedPublisher') { Remove-Item "Cert:\LocalMachine\$store\$prev" -ErrorAction SilentlyContinue }
}
Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null
New-Item -Force -Path $reg | Out-Null
Set-ItemProperty -Path $reg -Name DriverCert -Value $thumb
}
# The ETA tab in Speakers (ETA) > Properties: the INF names this CLSID as the endpoint's page provider.
$clsid = 'HKLM:\SOFTWARE\Classes\CLSID\{2E943831-5106-43A6-9038-58D7650886F2}'
New-Item -Force -Path "$clsid\InprocServer32" -Value (Join-Path $dest 'eta-proppage.dll') | Out-Null
Set-ItemProperty -Path "$clsid\InprocServer32" -Name ThreadingModel -Value Apartment
Set-ItemProperty -Path $clsid -Name '(default)' -Value 'ETA tab'
# ETA Direct: DAWs find it under SOFTWARE\ASIO (where Windows hosts look for ASIO drivers) and load the CLSID's DLL.
$direct = '{23B1984D-9BF0-4401-B781-B99047AD125D}'
New-Item -Force -Path "HKLM:\SOFTWARE\Classes\CLSID\$direct\InprocServer32" -Value (Join-Path $dest 'eta-direct.dll') | Out-Null
Set-ItemProperty -Path "HKLM:\SOFTWARE\Classes\CLSID\$direct\InprocServer32" -Name ThreadingModel -Value Apartment
Set-ItemProperty -Path "HKLM:\SOFTWARE\Classes\CLSID\$direct" -Name '(default)' -Value 'ETA Direct'
New-Item -Force -Path 'HKLM:\SOFTWARE\ASIO\ETA Direct' | Out-Null
Set-ItemProperty -Path 'HKLM:\SOFTWARE\ASIO\ETA Direct' -Name CLSID -Value $direct
Set-ItemProperty -Path 'HKLM:\SOFTWARE\ASIO\ETA Direct' -Name Description -Value 'ETA Direct'
if ($speaker) {
    & (Join-Path $dest 'eta-driver.exe') install (Join-Path $dest 'driver\SimpleAudioSample.inf')
    $code = $LASTEXITCODE
    $failed = $code -and $code -ne 3   # said at the end: eta-send, stopped above, plays without the driver too
    $restart = $code -eq 3 -or $old   # 3: installed, the device starts after a restart (older eta-driver.exe: 0)
}

Write-Host "4/5 starting eta-send at logon (interface $Interface)"
$action = New-ScheduledTaskAction -Execute (Join-Path $dest 'eta-send.exe') -Argument "--iface `"$Interface`" --driver" -WorkingDirectory $dest
$trigger = New-ScheduledTaskTrigger -AtLogOn -User $env:USERNAME
$principal = New-ScheduledTaskPrincipal -UserId $env:USERNAME -LogonType S4U   # runs hidden, no password stored
$settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit ([TimeSpan]::Zero) `
    -RestartCount 999 -RestartInterval (New-TimeSpan -Minutes 1) -MultipleInstances IgnoreNew
Register-ScheduledTask -TaskName $task -Action $action -Trigger $trigger -Principal $principal -Settings $settings -Force | Out-Null
Start-ScheduledTask -TaskName $task

Write-Host '5/5 adding ETA Player to Start and the folder to PATH (eta-tui, eta-send)'
$lnk = (New-Object -ComObject WScript.Shell).CreateShortcut($startMenu)
$lnk.TargetPath = Join-Path $dest 'eta-player.exe'
$lnk.WorkingDirectory = $dest
$lnk.Description = 'Play music bit-perfect through ETA; status, pairing and settings'
$lnk.Save()
$path = [Environment]::GetEnvironmentVariable('Path', 'Machine')
if (($path -split ';') -notcontains $dest) { [Environment]::SetEnvironmentVariable('Path', "$path;$dest", 'Machine') }

Write-Host ''
if ($failed) { throw "The driver for Speakers (ETA) could not be installed (eta-driver.exe ended with $code). Everything else is installed: ETA Direct (ASIO) and ETA Player." }
if ($speaker) { Write-Host 'Done. Choose Speakers (ETA) as the output, or ETA Direct in a DAW (ASIO driver type), and play, or play files bit-perfect in ETA Player (Start menu).' }
else { Write-Host 'Done. Choose ETA Direct in a DAW or player (ASIO output), or play files bit-perfect in ETA Player (Start menu).' }
Write-Host 'ETA Player also shows the receiver, lets other computers pair (Allow) and has the settings; so does the ETA tab (Win+R mmsys.cpl > Speakers (ETA) > Properties) and eta-tui.'
Write-Host 'If the receiver is paired with another computer, choose Allow in ETA Player there, or use eta-tui on the receiver (key p).'
if ($speaker -and $restart) {
    Write-Host ''
    Write-Host 'Restart Windows to finish: Speakers (ETA) starts after the restart.'
    exit 3   # installed; eta-setup.iss says the same in its own window
}
