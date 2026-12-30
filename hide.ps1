$sec0 = 'Pr0be-' + [guid]::NewGuid().ToString('N').Substring(0,12); $sec = ConvertTo-SecureString $sec0 -AsPlainText -Force
New-LocalUser user2 -Password $sec | Out-Null; Add-LocalGroupMember Users user2; Add-LocalGroupMember 'Remote Desktop Users' user2
Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Terminal Server' fDenyTSConnections 0
cmdkey /generic:TERMSRV/127.0.0.2 /user:user2 /pass:$sec0 | Out-Null
reg add "HKCU\Software\Microsoft\Terminal Server Client" /v AuthenticationLevelOverride /t REG_DWORD /d 0 /f | Out-Null
Start-Process mstsc '/v:127.0.0.2'
for ($i=0; $i -lt 60 -and -not ((query session) -match 'user2.*Active'); $i++) { sleep 1 }; "signed in after $i s"; sleep 8
$d = 'C:\Program Files\Prb'; mkdir $d | Out-Null; Copy-Item C:\Windows\System32\PING.EXE $d\pcon.exe
$b = [IO.File]::ReadAllBytes("$d\pcon.exe"); $pe = [BitConverter]::ToInt32($b, 0x3c); "subsystem was $($b[$pe+0x5c])"; $b[$pe+0x5c] = 2; [IO.File]::WriteAllBytes("$d\pgui.exe", $b)
Set-Content C:\Users\Public\look.ps1 @'
Add-Type @"
using System; using System.Text; using System.Runtime.InteropServices; using System.Collections.Generic;
public class E { delegate bool P(IntPtr h, IntPtr l); [DllImport("user32.dll")] static extern bool EnumWindows(P p, IntPtr l); [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
[DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n); [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
public static List<string> All() { var o = new List<string>(); EnumWindows((h,l)=>{ if (IsWindowVisible(h)) { var c=new StringBuilder(200); var t=new StringBuilder(200); GetClassName(h,c,200); GetWindowText(h,t,200); if (c.ToString().Contains("onsole") || t.ToString().Contains(".exe")) o.Add(c+" '"+t+"'"); } return true; }, IntPtr.Zero); return o; } }
"@
"visible console windows: $([E]::All() -join '; ')" | Set-Content C:\Users\Public\look.txt
'@
Register-ScheduledTask look -Force -Action (New-ScheduledTaskAction -Execute conhost.exe -Argument '--headless powershell.exe -NoProfile -ExecutionPolicy Bypass -File C:\Users\Public\look.ps1') -Principal (New-ScheduledTaskPrincipal -UserId user2 -LogonType Interactive) | Out-Null
foreach ($c in @('plain', "$d\pcon.exe", '-n 100 127.0.0.1'), @('conhost', 'conhost.exe', "--headless `"$d\pcon.exe`" -n 100 127.0.0.1"), @('gui copy', "$d\pgui.exe", '-n 100 127.0.0.1')) {
  Register-ScheduledTask t -Force -Action (New-ScheduledTaskAction -Execute $c[1] -Argument $c[2] -WorkingDirectory $d) -Principal (New-ScheduledTaskPrincipal -UserId user2 -LogonType Interactive) | Out-Null
  Start-ScheduledTask t; sleep 3; rm C:\Users\Public\look.txt -ea 0; Start-ScheduledTask look; sleep 6
  "--- $($c[0]): task $((Get-ScheduledTask t).State); $(gc C:\Users\Public\look.txt -ea 0); running: $((Get-Process pcon,pgui -ea 0 | % { "$($_.Name) in session $($_.SessionId)" }) -join ', ')"
  Stop-ScheduledTask t; sleep 2; "    after Stop-ScheduledTask: $((Get-Process pcon,pgui -ea 0).Name -join ', ')"
  Get-Process pcon,pgui -ea 0 | Stop-Process -Force
  Start-ScheduledTask t; sleep 3; Get-Process pcon,pgui -ea 0 | Stop-Process -Force; sleep 2
  "    after the program was killed: task $((Get-ScheduledTask t).State), result $((Get-ScheduledTaskInfo t).LastTaskResult)"
}
