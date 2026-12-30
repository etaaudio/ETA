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


function As-System($name, $code) {
  Remove-Item C:\Users\Public\$name.txt -ea 0
  Set-Content C:\Users\Public\$name.ps1 "`$ErrorActionPreference='Stop'; try { $code } catch { `"refused: `$_`" }"
  Register-ScheduledTask -TaskName $name -Force -Action (New-ScheduledTaskAction -Execute cmd.exe -Argument "/c powershell.exe -NoProfile -ExecutionPolicy Bypass -File C:\Users\Public\$name.ps1 > C:\Users\Public\$name.txt 2>&1") -Principal (New-ScheduledTaskPrincipal -UserId SYSTEM -LogonType ServiceAccount) | Out-Null
  Start-ScheduledTask $name; Start-Sleep 1; for ($i = 0; (Get-ScheduledTask $name).State -eq 'Running' -and $i -lt 20; $i++) { Start-Sleep 1 }
  "$name after $i s, result $((Get-ScheduledTaskInfo $name).LastTaskResult): $(gc C:\Users\Public\$name.txt -ea 0)"
  Unregister-ScheduledTask $name -Confirm:$false
}
function Look($t) {
  "file: $(Test-Path C:\Windows\System32\Tasks\$t)"; schtasks /query /tn $t /v /fo list 2>&1 | sls 'Run As|Logon Mode|Status|Last Result|Task To'
  Start-ScheduledTask $t; Start-Sleep 4; $r = Get-ScheduledTask $t
  "    principal '$($r.Principal.UserId)' trigger '$($r.Triggers[0].UserId)' $($r.Principal.LogonType) state $($r.State), result $('{0:x}' -f (Get-ScheduledTaskInfo $t).LastTaskResult), wrote: $((gc C:\Users\Public\s4u.txt -ea 0) -join ' ')"
  Remove-Item C:\Users\Public\s4u.txt -ea 0; Stop-ScheduledTask $t
}
$act = "New-ScheduledTaskAction -Execute cmd.exe -Argument '/c (whoami & echo %LOCALAPPDATA%) > C:\Users\Public\s4u.txt & ping -n 20 127.0.0.1'"
foreach ($u in 'user2', "$env:COMPUTERNAME\user2") {
  As-System 'sysA' "Register-ScheduledTask -TaskName probeA -Action ($act) -Trigger (New-ScheduledTaskTrigger -AtLogOn -User '$u') -Principal (New-ScheduledTaskPrincipal -UserId '$u' -LogonType S4U) -Force | Out-Null; 'registered'"
  Look probeA
}
'--- updated from Interactive, registered by the administrator, to S4U by SYSTEM'
Invoke-Expression "Register-ScheduledTask -TaskName probeB -Action ($act) -Trigger (New-ScheduledTaskTrigger -AtLogOn -User user2) -Principal (New-ScheduledTaskPrincipal -UserId user2 -LogonType Interactive) -Force | Out-Null"
As-System 'sysB' "Set-ScheduledTask -TaskName probeB -Principal (New-ScheduledTaskPrincipal -UserId user2 -LogonType S4U) | Out-Null; 'set'"
Look probeB
'--- update of the task of user2 by the administrator, principal as it is'
try { Set-ScheduledTask -TaskName probeA -Action (Invoke-Expression $act) -ErrorAction Stop | Out-Null; 'set' } catch { "refused: $_" }
Look probeA
'--- the administrator, exact error, COM'
try { $s = New-Object -ComObject Schedule.Service; $s.Connect(); $x = $s.GetFolder('\').GetTask('probeB').Xml -replace 'InteractiveToken|S4U','S4U'; $null = $s.GetFolder('\').RegisterTask('probeC', $x, 6, 'user2', $null, 2); 'COM: registered' } catch { "COM: $_" }
secedit /export /cfg s.inf /areas USER_RIGHTS | Out-Null; gc s.inf | sls BatchLogon
