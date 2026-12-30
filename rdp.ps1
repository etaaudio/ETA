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

Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Terminal Server' fDenyTSConnections 0
Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Terminal Server\WinStations\RDP-Tcp' UserAuthentication 0
Add-LocalGroupMember 'Remote Desktop Users' user2
  cmdkey /generic:TERMSRV/127.0.0.2 /user:user2 /pass:$pw | Out-Null
  reg add "HKCU\Software\Microsoft\Terminal Server Client" /v AuthenticationLevelOverride /t REG_DWORD /d 0 /f
  $m = Start-Process mstsc '/v:127.0.0.2' -PassThru; for ($i=0; $i -lt 60 -and -not ((query session) -match 'user2.*Active'); $i++) { sleep 1 }; "$i s; mstsc ended: $($m.HasExited)"; query session
# inside it: a program as boss2, as after an administrator's name and password
$s = (query session | ? { $_ -match 'user2\s+(\d+)' } | % { $Matches[1] }); "session of user2: $s '$(if ($s) { Who $s })'"
if ($s) {
  Set-Content C:\Users\Public\in.ps1 "Start-Process powershell '-NoProfile -Command `"whoami > C:\Users\Public\boss.txt; whoami /groups >> C:\Users\Public\boss.txt; (Get-Process -Id `$PID).SessionId >> C:\Users\Public\boss.txt`"' -WorkingDirectory C:\ -Credential (New-Object PSCredential boss2, (ConvertTo-SecureString '$pw' -AsPlainText -Force)) -Wait *> C:\Users\Public\in.txt"
  Register-ScheduledTask -TaskName inside -Action (New-ScheduledTaskAction -Execute powershell.exe -Argument '-NoProfile -ExecutionPolicy Bypass -File C:\Users\Public\in.ps1') -Principal (New-ScheduledTaskPrincipal -UserId user2 -LogonType Interactive) -Force | Out-Null
  Start-ScheduledTask inside; sleep 15
  gc C:\Users\Public\in.txt, C:\Users\Public\boss.txt -ea 0 | sls 'boss|High|Medium|^\d|Admin|error|denied'
}
exit 0
