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

function Try-Task($what, $u, $type, $asSystem) {
  Remove-Item C:\Users\Public\s4u.txt -ea 0
  $code = "`$ErrorActionPreference='Stop'; try { `$a = New-ScheduledTaskAction -Execute cmd.exe -Argument '/c (whoami & echo %LOCALAPPDATA%) > C:\Users\Public\s4u.txt & ping -n 20 127.0.0.1'; Register-ScheduledTask -TaskName probe -Action `$a -Trigger (New-ScheduledTaskTrigger -AtLogOn -User '$u') -Principal (New-ScheduledTaskPrincipal -UserId '$u' -LogonType $type) -Force | Out-Null; 'registered' } catch { `"refused: `$_`" }"
  if ($asSystem) {
    $enc = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes("& { $code } > C:\Users\Public\sys.txt"))
    Register-ScheduledTask -TaskName sys -Force -Action (New-ScheduledTaskAction -Execute powershell.exe -Argument "-NoProfile -EncodedCommand $enc") -Principal (New-ScheduledTaskPrincipal -UserId SYSTEM -LogonType ServiceAccount) | Out-Null
    Start-ScheduledTask sys; Start-Sleep 5; $said = gc C:\Users\Public\sys.txt -ea 0
  } else { $said = powershell -NoProfile -Command $code }
  "$what : $said"
  if ($said -match 'registered') {
    Start-ScheduledTask probe; Start-Sleep 4; $r = Get-ScheduledTask probe
    "    principal '$($r.Principal.UserId)' trigger '$($r.Triggers[0].UserId)' $($r.Principal.LogonType) state $($r.State), result $('{0:x}' -f (Get-ScheduledTaskInfo probe).LastTaskResult), wrote: $((gc C:\Users\Public\s4u.txt -ea 0) -join ' ')"
    Stop-ScheduledTask probe; Unregister-ScheduledTask probe -Confirm:$false
  }
}
Try-Task 'S4U me' $env:USERNAME S4U
Try-Task 'S4U user2' user2 S4U
Try-Task 'S4U PC\user2' "$env:COMPUTERNAME\user2" S4U
Try-Task 'S4U boss2 (administrator)' boss2 S4U
Try-Task 'Interactive user2' user2 Interactive
Try-Task 'S4U user2 as SYSTEM' user2 S4U $true
secedit /export /cfg s.inf /areas USER_RIGHTS | Out-Null; gc s.inf | sls BatchLogon
$id = (Get-LocalUser user2).SID.Value
(gc s.inf) -replace '^(SeBatchLogonRight = .*)$', "`$1,*$id" | Set-Content s2.inf -Encoding Unicode
secedit /configure /db s.sdb /cfg s2.inf /areas USER_RIGHTS | Out-Null
secedit /export /cfg s.inf /areas USER_RIGHTS | Out-Null; gc s.inf | sls BatchLogon
Try-Task 'S4U user2, may log on as a batch job' user2 S4U
Try-Task 'S4U user2 as SYSTEM, may log on as a batch job' user2 S4U $true
'--- schtasks'; schtasks /create /tn p3 /tr cmd.exe /sc onlogon /ru user2 /np /f 2>&1; 
# rename while in use
$d = 'C:\Program Files\Prb'; mkdir $d | Out-Null; Copy-Item C:\Windows\System32\PING.EXE $d\p.exe; Copy-Item C:\Windows\System32\winmm.dll $d\w.dll
$p = Start-Process $d\p.exe '-n 60 127.0.0.1' -PassThru -WindowStyle Hidden -WorkingDirectory C:\
sleep 1
try { Rename-Item $d "$d.x" -ea Stop; 'folder with a running exe: renamed'; Rename-Item "$d.x" $d } catch { "folder with a running exe: $_" }
try { Move-Item $d\p.exe "C:\Program Files\p.old" -ea Stop; 'running exe: moved' } catch { "running exe: $_" }
$f = [IO.File]::Open("$d\w.dll", 'Open', 'Read', 'Read')
try { Move-Item $d\w.dll "C:\Program Files\w.old" -ea Stop; 'dll open for reading: moved' } catch { "dll open for reading: $_" }
$f.Close()
