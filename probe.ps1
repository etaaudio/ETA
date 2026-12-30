$ErrorActionPreference = 'Continue'
Add-Type -Namespace W -Name T -MemberDefinition '[DllImport("wtsapi32.dll", CharSet=CharSet.Unicode)] public static extern bool WTSQuerySessionInformationW(IntPtr h, int s, int c, out IntPtr b, out int n);'
function Who($s) { $o = foreach ($c in 7,5) { $b=[IntPtr]::Zero; $n=0; if ([W.T]::WTSQuerySessionInformationW([IntPtr]::Zero,$s,$c,[ref]$b,[ref]$n)) { [Runtime.InteropServices.Marshal]::PtrToStringUni($b) } else { '?' } }; $o -join '\' }
$sid = [Diagnostics.Process]::GetCurrentProcess().SessionId
"session $sid, wts '$(Who $sid)', -1 '$(Who -1)', me $(whoami), EnableLUA $((gp HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Policies\System).EnableLUA)"
query session
"interactive: $([Environment]::UserInteractive)"
# a standard account and an administrator
$pw = 'Pr0be-' + [guid]::NewGuid().ToString('N').Substring(0,12)
$sec = ConvertTo-SecureString $pw -AsPlainText -Force
New-LocalUser user2 -Password $sec | Out-Null; Add-LocalGroupMember Users user2
New-LocalUser boss2 -Password $sec | Out-Null; Add-LocalGroupMember Administrators boss2
# S4U for another, standard user
$a = New-ScheduledTaskAction -Execute cmd.exe -Argument '/c (whoami & echo %LOCALAPPDATA%) > C:\Users\Public\s4u.txt & ping -n 20 127.0.0.1'
foreach ($u in 'user2', "$env:COMPUTERNAME\user2", (Get-LocalUser user2).SID.Value) {
  Remove-Item C:\Users\Public\s4u.txt -ea 0
  $t = New-ScheduledTaskTrigger -AtLogOn -User $u
  $p = New-ScheduledTaskPrincipal -UserId $u -LogonType S4U
  Register-ScheduledTask -TaskName probe -Action $a -Trigger $t -Principal $p -Force | Out-Null
  Start-ScheduledTask probe; sleep 4
  $r = Get-ScheduledTask probe
  "S4U as '$u': principal '$($r.Principal.UserId)' trigger '$($r.Triggers[0].UserId)' state $($r.State), result $((Get-ScheduledTaskInfo probe).LastTaskResult)"
  Get-Content C:\Users\Public\s4u.txt -ea 0
  Stop-ScheduledTask probe
}
# rename while in use
$d = 'C:\Program Files\Prb'; mkdir $d | Out-Null; Copy-Item C:\Windows\System32\PING.EXE $d\p.exe; Copy-Item C:\Windows\System32\winmm.dll $d\w.dll
$p = Start-Process $d\p.exe '-n 60 127.0.0.1' -PassThru -WindowStyle Hidden -WorkingDirectory C:\
sleep 1
try { Rename-Item $d "$d.x" -ea Stop; 'folder with a running exe: renamed'; Rename-Item "$d.x" $d } catch { "folder with a running exe: $_" }
try { Move-Item $d\p.exe "C:\Program Files\p.old" -ea Stop; 'running exe: moved' } catch { "running exe: $_" }
$f = [IO.File]::Open("$d\w.dll", 'Open', 'Read', 'Read')
try { Move-Item $d\w.dll "C:\Program Files\w.old" -ea Stop; 'dll open for reading: moved' } catch { "dll open for reading: $_" }
$f.Close()
# a session for user2 through RDP to this PC itself
Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Terminal Server' fDenyTSConnections 0
Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Terminal Server\WinStations\RDP-Tcp' UserAuthentication 0
Add-LocalGroupMember 'Remote Desktop Users' user2
Start-Service TermService; (Get-Service TermService).Status
netstat -an | Select-String ':3389'
$bin = (Get-Command msys2).Source; $bin
$root = 'D:\a\_temp\msys64\ucrt64\bin'; if (-not (Test-Path $root)) { $root = (gci -Recurse -Filter '*freerdp*.exe' "$env:RUNNER_TEMP" -ea 0 | select -First 1).DirectoryName }
gci $root -Filter '*freerdp*.exe' | % Name
$env:PATH = "$root;$env:PATH"
$exe = @('sdl-freerdp3.exe','sdl-freerdp.exe','sdl3-freerdp.exe','wfreerdp3.exe','wfreerdp.exe') | ? { Test-Path "$root\$_" } | select -First 1
"client $exe"
if ($exe) { $c = Start-Process "$root\$exe" "/v:127.0.0.1 /u:user2 /p:$pw /cert:ignore /size:800x600 /log-level:INFO" -PassThru -RedirectStandardOutput o.txt -RedirectStandardError e.txt; sleep 25; "client ended: $($c.HasExited) $($c.ExitCode)"; (gc o.txt,e.txt -ea 0) -replace [regex]::Escape($pw),'***' | select -Last 25 }
query session
if (-not ((query session) -match 'user2')) {
  cmdkey /generic:TERMSRV/127.0.0.2 /user:user2 /pass:$pw | Out-Null
  reg add "HKCU\Software\Microsoft\Terminal Server Client" /v AuthenticationLevelOverride /t REG_DWORD /d 0 /f
  $m = Start-Process mstsc '/v:127.0.0.2' -PassThru; sleep 30; "mstsc ended: $($m.HasExited)"; query session
}
# inside it: a program as boss2, as after an administrator's name and password
$s = (query session | ? { $_ -match 'user2\s+(\d+)' } | % { $Matches[1] }); "session of user2: $s '$(if ($s) { Who $s })'"
if ($s) {
  Set-Content C:\Users\Public\in.ps1 "Start-Process powershell '-NoProfile -Command `"whoami > C:\Users\Public\boss.txt; whoami /groups >> C:\Users\Public\boss.txt; (Get-Process -Id `$PID).SessionId >> C:\Users\Public\boss.txt`"' -WorkingDirectory C:\ -Credential (New-Object PSCredential boss2, (ConvertTo-SecureString '$pw' -AsPlainText -Force)) -Wait *> C:\Users\Public\in.txt"
  Register-ScheduledTask -TaskName inside -Action (New-ScheduledTaskAction -Execute powershell.exe -Argument '-NoProfile -ExecutionPolicy Bypass -File C:\Users\Public\in.ps1') -Principal (New-ScheduledTaskPrincipal -UserId user2 -LogonType Interactive) -Force | Out-Null
  Start-ScheduledTask inside; sleep 15
  gc C:\Users\Public\in.txt, C:\Users\Public\boss.txt -ea 0 | sls 'boss|High|Medium|^\d|Admin|error|denied'
}
exit 0
