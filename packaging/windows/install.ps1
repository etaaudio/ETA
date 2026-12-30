# ETA for Windows: install or update. SPDX-License-Identifier: MIT
# Run in an administrator PowerShell from the unzipped folder:
#   powershell -ExecutionPolicy Bypass -File install.ps1
# It uses the network Windows uses, or another one where the receiver answers; ETA Player's Network menu changes that.
# -Interface "Ethernet 2": always this adapter (eta-send.exe --list-interfaces lists them).
# Installs to C:\Program Files\ETA, adds ETA Direct (ASIO), and starts eta-send at logon of the account that is signed in.
# One account has the sender, and an update leaves it there. -TakeOver: the account that is signed in now gets it.
# Speakers (ETA) comes only with the tester-driver zip, on Windows 11 and with test signing on: its driver is test-signed until it is attestation-signed.
param([string]$Interface = 'auto', [switch]$TakeOver)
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

# Whose sender it is: the account signed in here, not the administrator whose password was typed for this script (eta-send's socket and ring
# are in its account's own folder). No one is signed in to a service's session: then the account this runs as.
function Sid($name) { try { ([Security.Principal.NTAccount]$name).Translate([Security.Principal.SecurityIdentifier]).Value } catch { } }   # none: the account is gone
Add-Type -Namespace Eta -Name Session -MemberDefinition '[DllImport("wtsapi32.dll", CharSet = CharSet.Unicode)] public static extern bool WTSQuerySessionInformationW(IntPtr server, int session, int what, out IntPtr text, out int bytes);'
$domain, $name = foreach ($what in 7, 5) {   # WTSDomainName, WTSUserName; -1: this session
    $text = [IntPtr]::Zero; $bytes = 0
    if ([Eta.Session]::WTSQuerySessionInformationW([IntPtr]::Zero, -1, $what, [ref]$text, [ref]$bytes)) { [Runtime.InteropServices.Marshal]::PtrToStringUni($text) } else { '' }
}
$me = [Security.Principal.WindowsIdentity]::GetCurrent().Name
$user = if ($name) { "$domain\$name" } else { $me }
# An update leaves the sender with the account that has it. Not with this administrator, if someone else is signed in: setups up to 2.8.0-beta.1 put it there.
$owner = (Get-ScheduledTask -TaskName $task -ErrorAction SilentlyContinue).Principal.UserId
$ownerSid = if ($owner) { Sid $owner }
$stays = $ownerSid -and $ownerSid -notin (Sid $user), (Sid $me) -and -not $TakeOver

# An update makes a folder of its own beside $dest: new\ is the whole copy, old\ gets what it takes the place of, and swap.txt, with the names
# of the files, is there only while they change places. So one that finds swap.txt first ends that swap, or takes it back if a file is held;
# without swap.txt a folder is only left over.
$work = "$dest.update.$([guid]::NewGuid().ToString('N'))"
function Move-File($from, $to) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $to) | Out-Null
    for ($i = 1; ; $i++) {
        try { Move-Item -LiteralPath $from $to -ErrorAction Stop; return }   # also an .exe or .dll that runs
        catch { if ($i -eq 10) { throw "$from can't be moved, another program has it open: $_" } }
        Start-Sleep 1   # a virus scanner lets go of it
    }
}
function Swap-Files($folder) {   # goes on from wherever it was
    foreach ($f in Get-Content "$folder\swap.txt") {
        if (-not (Test-Path "$folder\new\$f")) { continue }
        if (Test-Path "$dest\$f") { Move-File "$dest\$f" "$folder\old\$f" }
        Move-File "$folder\new\$f" "$dest\$f"
    }
    Remove-Item "$folder\swap.txt"   # from here on the new version is the one
}
function Undo-Swap($folder) {
    foreach ($f in Get-Content "$folder\swap.txt") {
        if ((Test-Path "$dest\$f") -and -not (Test-Path "$folder\new\$f")) { Move-File "$dest\$f" "$folder\new\$f" }
        if (Test-Path "$folder\old\$f") { Move-File "$folder\old\$f" "$dest\$f" }
    }
    Remove-Item "$folder\swap.txt"
}
$startMenu = Join-Path $env:ProgramData 'Microsoft\Windows\Start Menu\Programs\ETA Player.lnk'

try {
Write-Host "1/5 copying to a folder beside $dest"
New-Item -ItemType Directory -Force -Path "$work\new" | Out-Null
Copy-Item -Recurse -Force (Join-Path $here '*') "$work\new"

Write-Host "2/5 stopping an older copy and putting the new one in $dest"
Stop-ScheduledTask -TaskName $task -ErrorAction SilentlyContinue
Get-Process eta-send -ErrorAction SilentlyContinue | Stop-Process -Force
Get-Process eta-player -ErrorAction SilentlyContinue | Stop-Process -Force   # it keeps its playlist on disk
Get-Process eta-meta -ErrorAction SilentlyContinue | Wait-Process -Timeout 60 -ErrorAction SilentlyContinue   # Tidy Up's engine: it ends by itself then, but may still be moving a file
Start-Sleep 1
foreach ($unfinished in Get-Item "$dest.update.*\swap.txt") {
    try { Swap-Files $unfinished.DirectoryName } catch { Undo-Swap $unfinished.DirectoryName }
}
$files = Get-ChildItem "$work\new" -Recurse -File | ForEach-Object { $_.FullName.Substring("$work\new\".Length) }
$list = [IO.StreamWriter](Join-Path $work 'files.txt')
foreach ($f in $files) { $list.WriteLine($f) }
$list.Flush(); $list.BaseStream.Flush($true); $list.Close()   # on the disk before the first file moves, for a power cut
Rename-Item "$work\files.txt" swap.txt
Swap-Files $work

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
$send = Join-Path $dest 'eta-send.exe'
$options = "--iface `"$Interface`" --driver"
if ((Sid $user) -eq (Sid $me)) {
    $action = New-ScheduledTaskAction -Execute $send -Argument $options -WorkingDirectory $dest
    $principal = New-ScheduledTaskPrincipal -UserId $user -LogonType S4U   # runs hidden, no password stored
} else {   # Windows lets nobody register S4U for another account. In that account's session, conhost keeps eta-send without a window
    $action = New-ScheduledTaskAction -Execute 'conhost.exe' -Argument "--headless `"$send`" $options" -WorkingDirectory $dest
    $principal = New-ScheduledTaskPrincipal -UserId $user -LogonType Interactive
}
$trigger = New-ScheduledTaskTrigger -AtLogOn -User $user
$settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit ([TimeSpan]::Zero) `
    -RestartCount 999 -RestartInterval (New-TimeSpan -Minutes 1) -MultipleInstances IgnoreNew
if (-not $stays) {
    Register-ScheduledTask -TaskName $task -Action $action -Trigger $trigger -Principal $principal -Settings $settings -Force | Out-Null
    Start-ScheduledTask -TaskName $task
}
} finally {   # after an error too: the version from before, whole, and its sender
    try { if (Test-Path "$work\swap.txt") { Undo-Swap $work } }
    finally {
        Start-ScheduledTask -TaskName $task -ErrorAction SilentlyContinue   # does nothing if it runs
        # What a program still has open stays until the next update. *.old: from setups up to 2.8.0-beta.1
        Get-Item "$dest.update.*" | Where-Object { -not (Test-Path "$($_.FullName)\swap.txt") } | Remove-Item -Recurse -Force -ErrorAction SilentlyContinue
        Get-ChildItem $dest -Filter '*.old' -ErrorAction SilentlyContinue | Remove-Item -Force -ErrorAction SilentlyContinue
    }
}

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
$end = 0   # installed; eta-setup.iss says these in its own window
if ($stays) {
    Write-Host ''
    Write-Host "The sender stays with $owner, and ETA Player works in that account only. To move it to ${user}: run this again with -TakeOver."
    $end += 4
}
if ($speaker -and $restart) {
    Write-Host ''
    Write-Host 'Restart Windows to finish: Speakers (ETA) starts after the restart.'
    $end += 3
}
exit $end
