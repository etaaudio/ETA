$s = New-ScheduledTaskSettingsSet -RestartCount 999 -RestartInterval (New-TimeSpan -Minutes 1) -MultipleInstances IgnoreNew
$n = 0
foreach ($c in @('cmd.exe', '/c echo x>>C:\Users\Public\0.txt & exit 1'), @('conhost.exe', '--headless cmd.exe /c "echo x>>C:\Users\Public\1.txt & exit 1"')) { foreach ($l in 'S4U', 'Interactive') {
  Register-ScheduledTask "t$n" -Force -Settings $s -Action (New-ScheduledTaskAction -Execute $c[0] -Argument $c[1].Replace('\0.', "\$n.").Replace('\1.', "\$n.")) -Principal (New-ScheduledTaskPrincipal -UserId $env:USERNAME -LogonType $l) | Out-Null
  Start-ScheduledTask "t$n"; $n++ } }
sleep 80
0..3 | % { "t${_}: ran $(@(gc C:\Users\Public\$_.txt -ea 0).Count) times, result $((Get-ScheduledTaskInfo "t$_").LastTaskResult), state $((Get-ScheduledTask "t$_").State)" }
