# Updates ETA where an update can go wrong, with the normal installer and zip in dist/, in Windows PowerShell, which the setup uses too:
#   powershell -ExecutionPolicy Bypass -File tests\windows_update_test.ps1 accounts   whose sender it is, on a PC with several accounts
#   ... files                                                                          a file in use
#   ... stops 0 2                                                                      install.ps1 killed at each of its lines (this: every second one from line 0)
# Only on GitHub's runners, as an administrator: it makes accounts, and the machine is thrown away afterwards.
# SPDX-License-Identifier: MIT
param([string]$Part, [int]$From = 0, [int]$Of = 1)
$ErrorActionPreference = $global:ErrorActionPreference = 'Stop'
if (-not $env:GITHUB_ACTIONS) { throw 'This installs and removes ETA on this PC and makes accounts: only for a machine that is thrown away.' }
$root = Split-Path -Parent $PSScriptRoot
$dest = "$env:ProgramFiles\ETA"
$T = 'C:\eta-test'   # where the other accounts can read too
$setup = (Get-Item "$root\dist\ETA-*-windows-setup.exe").FullName
$fails = 0
function Check($what, $ok, $got) { if ($ok) { Write-Host "ok: $what" } else { Write-Host "FAIL: $what"; $got | ForEach-Object { Write-Host "    $_" }; $script:fails++ } }

# Two versions: the zip, and the same with other bytes in each file, one more file and one less
New-Item -ItemType Directory "$T\a", "$T\b" | Out-Null
Expand-Archive (Get-Item "$root\dist\eta-windows-*.zip" | Where-Object Name -NotMatch 'tester').FullName "$T\a"
Copy-Item -Recurse "$T\a\*" "$T\b"
Get-ChildItem "$T\b" -Recurse -File | ForEach-Object { Add-Content $_.FullName "`n" }
Set-Content "$T\b\only-in-b.txt" b
Remove-Item "$T\b\LICENSE"

# <folder>: each file in it with its contents' hash
function Files($dir) { Get-ChildItem $dir -Recurse -File -ErrorAction SilentlyContinue | ForEach-Object { "$($_.FullName.Substring($dir.Length)) $((Get-FileHash $_.FullName).Hash)" } | Sort-Object }
function Task { Get-ScheduledTask -TaskName 'ETA sender' -ErrorAction SilentlyContinue }
function Leftovers { Get-ChildItem $env:ProgramFiles | Where-Object Name -Like 'ETA.*' | ForEach-Object FullName; Get-ChildItem $dest -Filter '*.old' -ErrorAction SilentlyContinue | ForEach-Object FullName }
# Whose eta-send runs, once it does so for 3 seconds: one that ends at once doesn't count
function Sender {
    for ($i = 0; $i -lt 15; $i++) {
        $p = @(Get-CimInstance Win32_Process -Filter "Name='eta-send.exe'" | Where-Object { ((Get-Date) - $_.CreationDate).TotalSeconds -gt 3 })
        if ($p) { return ($p | ForEach-Object { (Invoke-CimMethod $_ -MethodName GetOwner).User }) -join ', ' }
        Start-Sleep 1
    }
    'nobody'
}
# <folder of the version> [<options of install.ps1>] [<line to be killed at> <the how manieth time it gets there>]: its exit code, and $said
function Install($zip, $options = '', $line = 0, $time = 1) {
    $kill = if ($line) { "`$global:n = 0; Set-PSBreakpoint -Script '$zip\install.ps1' -Line $line -Action { if (++`$global:n -eq $time) { [Environment]::Exit(99) } } | Out-Null; " }
    $ErrorActionPreference = 'Continue'
    $script:said = powershell -NoProfile -ExecutionPolicy Bypass -Command "$kill& '$zip\install.ps1' $options; exit `$LASTEXITCODE" 2>&1 | ForEach-Object { "$_" }
    $LASTEXITCODE
}
# <what> <folder>: ETA is this version and works, and nothing is left over
function Check-Whole($what, $zip) {
    $have = Files $dest; $missing = Files $zip | Where-Object { $have -notcontains $_ }
    $not = @(if ($missing) { "other or missing files: $missing" }; $l = Leftovers; if ($l) { "left over: $l" }; $s = Sender; if ($s -ne $env:USERNAME) { "the sender runs for $s" }
        if (-not (Test-Path 'HKLM:\SOFTWARE\ASIO\ETA Direct')) { 'no ETA Direct' }
        if (-not (Test-Path "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\ETA Player.lnk")) { 'not in the Start menu' }
        if (@([Environment]::GetEnvironmentVariable('Path', 'Machine') -split ';' | Where-Object { $_ -eq $dest }).Count -ne 1) { 'not in PATH once' })
    Check $what (-not $not) ($not + $said)
}

if ($Part -eq 'files') {
    $code = Install "$T\a"; Check-Whole "installed ($code)" "$T\a"
    $before = Files $dest
    foreach ($name in 'uninstall.ps1', 'eta-direct.dll', 'eta-send.exe') {
        $held = [IO.File]::Open("$dest\$name", 'Open', 'Read', 'Read')   # as a virus scanner holds it
        $code = Install "$T\b"
        Check "$name is held: the update stops ($code)" ($code -eq 1) $said
        $now = Files $dest
        Check '  the old version is back, whole' ("$now" -eq "$before") (Compare-Object $before $now | ForEach-Object { "$($_.SideIndicator) $($_.InputObject)" })
        $s = Sender; Check '  the sender runs' ($s -eq $env:USERNAME) $s, $said
        $held.Close()
    }
    $held = [IO.File]::Open("$dest\eta-tui.exe", 'Open', 'Read', 'Read')
    $p = Start-Process "$setup" '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' -Wait -PassThru
    Check 'the setup says so' ($p.ExitCode -eq 101) "exit code $($p.ExitCode)"
    $held.Close()
    # A file held for a moment only
    $hold = Start-Process powershell "-NoProfile -Command `"`$f = [IO.File]::Open('$dest\eta-tui.exe', 'Open', 'Read', 'Read'); Set-Content $T\held x; Start-Sleep 8`"" -PassThru -WindowStyle Hidden
    while (-not (Test-Path "$T\held")) { Start-Sleep -Milliseconds 100 }
    $code = Install "$T\b"; Check-Whole "a file held for 8 seconds: updated ($code)" "$T\b"
    # A DLL that a program has loaded can be renamed, not deleted
    $daw = Start-Process powershell "-NoProfile -Command `"Add-Type -Namespace K -Name L -MemberDefinition '[DllImport(\`"kernel32.dll\`", CharSet=CharSet.Unicode)] public static extern IntPtr LoadLibraryW(string f);'; if ([K.L]::LoadLibraryW('$dest\eta-direct.dll') -ne 0) { Set-Content $T\loaded x }; Start-Sleep 600`"" -PassThru -WindowStyle Hidden
    for ($i = 0; -not (Test-Path "$T\loaded") -and $i -lt 30; $i++) { Start-Sleep 1 }
    Check 'a program has eta-direct.dll loaded' (Test-Path "$T\loaded")
    $code = Install "$T\a"
    $have = Files $dest; $missing = Files "$T\a" | Where-Object { $have -notcontains $_ }
    Check "  updated all the same ($code)" ($code -eq 0 -and -not $missing) $missing, $said
    Stop-Process $daw; $daw.WaitForExit()
    $code = Install "$T\b"; Check-Whole "  the program is closed: the next update clears its copy ($code)" "$T\b"
    & "$dest\uninstall.ps1" *> $null
    Check 'removed' (-not (Test-Path $dest) -and -not (Leftovers) -and -not (Task)) (Leftovers)
}

if ($Part -eq 'stops') {
    # Each line where a statement starts, from the first that changes something on
    $ast = [Management.Automation.Language.Parser]::ParseFile("$T\a\install.ps1", [ref]$null, [ref]$null)
    $first = ($ast.FindAll({ $args[0] -is [Management.Automation.Language.CommandAst] -and "$($args[0])" -like "Write-Host '1/5*" }, $true))[0].Extent.StartLineNumber
    $all = $ast.FindAll({ $args[0] -is [Management.Automation.Language.PipelineBaseAst] -and $args[0].Parent -isnot [Management.Automation.Language.PipelineBaseAst] }, $true)
    $functions = $ast.FindAll({ $args[0] -is [Management.Automation.Language.FunctionDefinitionAst] }, $true) | ForEach-Object { $_.Extent.StartLineNumber..$_.Extent.EndLineNumber }
    $lines = @($all | ForEach-Object { $_.Extent.StartLineNumber } | Where-Object { $_ -ge $first -or $functions -contains $_ } | Sort-Object -Unique)
    # the first time it gets there, and in the middle of what it repeats
    $stops = @(foreach ($l in $lines) { , @($l, 1); , @($l, 4) })
    # Undo-Swap runs only if a file is held
    $undo = $ast.FindAll({ $args[0] -is [Management.Automation.Language.FunctionDefinitionAst] -and $args[0].Name -eq 'Undo-Swap' }, $true) | ForEach-Object { $_.Extent.StartLineNumber..$_.Extent.EndLineNumber }
    $versions = "$T\a", "$T\b"
    $code = Install $versions[0]; Check-Whole "installed ($code)" $versions[0]
    $killed = 0
    for ($i = $From; $i -lt $stops.Count; $i += $Of) {
        $line, $time = $stops[$i]
        $before = Files $dest
        $held = if ($undo -contains $line) { [IO.File]::Open("$dest\eta-tui.exe", 'Open', 'Read', 'Read') }
        $code = Install $versions[1] '' $line $time
        if ($held) {
            $held.Close()
            if ($time -eq 1) { Check "eta-tui.exe is held, killed at line $line, in the undo" ($code -eq 99) $code, $said }
            if ($code -ne 99) { continue }   # it doesn't get there so often, and changed nothing
        }
        if ($code -ne 99) { $versions = $versions[1], $versions[0]; continue }   # it doesn't get there (so often), and updated
        $killed++
        $changed = "$(Files $dest)" -ne "$before"
        $name = ('direct-check.exe', 'eta-tui.exe')[$i % 2]   # the first and one of the last to change places
        if ($changed -and (Test-Path "$dest\$name")) {   # the next one can't finish either: then one of the two versions, not half of each
            $held = [IO.File]::Open("$dest\$name", 'Open', 'Read', 'Read')
            $code = Install $versions[1]
            $held.Close()
            $now = Files $dest
            Check "killed at line $line, time ${time}, and then $name is held: one version, whole ($code)" ($code -eq 1 -and ("$now" -eq "$before" -or -not (Files $versions[1] | Where-Object { $now -notcontains $_ }))) (Compare-Object $before $now | ForEach-Object { "$($_.SideIndicator) $($_.InputObject)" })
        }
        $code = Install $versions[1]
        Check-Whole "killed at line $line, time ${time}: the next one ends right ($code)" $versions[1]
        $versions = $versions[1], $versions[0]
    }
    Check "it was killed $killed times" ($killed -ge 10)
}

if ($Part -eq 'accounts') {
    # anna uses the PC, with a standard account. boss is the administrator whose name and password she types. This runner's own account is a third.
    $password = 'Aa1-' + [guid]::NewGuid().ToString('N').Substring(0, 12)
    $secret = ConvertTo-SecureString $password -AsPlainText -Force
    foreach ($a in 'anna', 'boss', 'gone') { New-LocalUser $a -Password $secret | Out-Null; Add-LocalGroupMember Users $a }
    Add-LocalGroupMember Administrators boss; Add-LocalGroupMember 'Remote Desktop Users' anna
    # anna signs in, by Remote Desktop from this PC to itself
    Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Terminal Server' fDenyTSConnections 0
    New-Item -Force 'HKCU:\Software\Microsoft\Terminal Server Client' | Out-Null
    Set-ItemProperty 'HKCU:\Software\Microsoft\Terminal Server Client' AuthenticationLevelOverride 0
    cmdkey /generic:TERMSRV/127.0.0.2 "/user:anna" "/pass:$password" | Out-Null
    Start-Process mstsc '/v:127.0.0.2'
    for ($i = 0; -not ((query session) -match 'anna.*Active') -and $i -lt 90; $i++) { Start-Sleep 1 }
    if (-not ((query session) -match 'anna.*Active')) { throw 'anna could not sign in by Remote Desktop' }
    Start-Sleep 5
    # Windows' question "allow this app to make changes?" is answered yes for administrators, as nobody is here to click
    Set-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Policies\System' ConsentPromptBehaviorAdmin 0

    # <script>: runs it in anna's session, as she. What it writes to $T\out.txt
    icacls $T /grant 'Users:(OI)(CI)M' | Out-Null
    function As-Anna($code) {
        Remove-Item "$T\out.txt" -ErrorAction SilentlyContinue
        Set-Content "$T\anna.ps1" "try { $code } catch { `"error: `$_`" | Add-Content $T\out.txt }"
        Register-ScheduledTask -TaskName anna -Force -Action (New-ScheduledTaskAction -Execute powershell.exe -Argument "-NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File $T\anna.ps1") `
            -Principal (New-ScheduledTaskPrincipal -UserId anna -LogonType Interactive) | Out-Null
        Start-ScheduledTask -TaskName anna; Start-Sleep 1
        for ($i = 0; (Get-ScheduledTask -TaskName anna).State -eq 'Running' -and $i -lt 120; $i++) { Start-Sleep 1 }
        (Get-Content "$T\out.txt" -ErrorAction SilentlyContinue) -join "`n"
    }
    # <program> <options>: anna starts it, with the name and password of boss. Its exit code
    function As-Anna-With-Boss($file, $options) {
        Set-Content "$T\boss.ps1" "`$p = Start-Process '$file' '$options' -Verb RunAs -Wait -PassThru -WindowStyle Hidden; Set-Content $T\code.tmp `$p.ExitCode; Rename-Item $T\code.tmp code.txt"
        Remove-Item "$T\code.txt" -ErrorAction SilentlyContinue
        $said = As-Anna "Start-Process powershell '-NoProfile -ExecutionPolicy Bypass -File $T\boss.ps1' -WorkingDirectory C:\ -Credential (New-Object PSCredential boss, (ConvertTo-SecureString '$password' -AsPlainText -Force))"
        for ($i = 0; -not (Test-Path "$T\code.txt") -and $i -lt 120; $i++) { Start-Sleep 1 }   # she can't wait for a program of another account
        if (Test-Path "$T\code.txt") { (Get-Content "$T\code.txt").Trim() } else { "none after 2 minutes $said" }
    }
    # What anna's ETA Player gets from the sender, and the console windows she sees
    Set-Content "$T\ask.ps1" @'
Add-Type @"
using System; using System.Net; using System.Net.Sockets; using System.Runtime.InteropServices; using System.Text;
public class Un : EndPoint { string p; public Un(string s) { p = s; } public override AddressFamily AddressFamily { get { return AddressFamily.Unix; } }
    public override SocketAddress Serialize() { var a = new SocketAddress(AddressFamily.Unix, 110); var b = Encoding.UTF8.GetBytes(p); for (int i = 0; i < b.Length; i++) a[2 + i] = b[i]; return a; } }
public static class See { delegate bool F(IntPtr h, IntPtr l); [DllImport("user32.dll")] static extern bool EnumWindows(F f, IntPtr l); [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n); [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
    public static int Windows() { int n = 0; EnumWindows((h, l) => { var c = new StringBuilder(99); var t = new StringBuilder(299); GetClassName(h, c, 99); GetWindowText(h, t, 299); if (IsWindowVisible(h) && c.ToString() == "ConsoleWindowClass" && t.ToString().Contains("eta-send")) n++; return true; }, IntPtr.Zero); return n; } }
"@
$s = New-Object Net.Sockets.Socket ([Net.Sockets.AddressFamily]::Unix, [Net.Sockets.SocketType]::Stream, [Net.Sockets.ProtocolType]::Unspecified)
try { $s.Connect((New-Object Un "$env:LOCALAPPDATA\ETA\eta-send.sock")); $s.ReceiveTimeout = 5000; $null = $s.Send([Text.Encoding]::ASCII.GetBytes("status`n"))
    $b = New-Object byte[] 9; $n = $s.Receive($b); $answer = [Text.Encoding]::ASCII.GetString($b, 0, $n) } catch { $answer = "nothing: $_" }
"$(if ($answer -like '{*') { 'the sender answers' } else { $answer }), $([See]::Windows()) windows of eta-send"
'@
    function Ask { As-Anna "powershell -NoProfile -ExecutionPolicy Bypass -File $T\ask.ps1 | Set-Content $T\out.txt" }
    $silent = '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART'
    # <what> <exit code> <whose sender it is now> [<the exit code it should be>]
    function Check-Owner($what, $code, $who, $want = 0) {
        $of = (Task).Principal.UserId; $s = Sender
        Check "$what ($code): the sender is ${who}'s and runs" ("$code" -eq "$want" -and ($of -split '\\')[-1] -eq $who -and $s -eq $who) "exit code $code, task of $of, runs for $s", $said
    }

    $code = As-Anna-With-Boss $setup $silent
    Check-Owner 'anna installs ETA with the password of boss' $code anna
    $a = Ask; Check '  her ETA Player reaches the sender, and she sees no window of it' ($a -eq 'the sender answers, 0 windows of eta-send') $a
    $code = As-Anna-With-Boss $setup $silent
    Check-Owner 'anna updates' $code anna
    $a = Ask; Check '  her ETA Player reaches the sender' ($a -like 'the sender answers*') $a

    $p = Start-Process $setup $silent -Wait -PassThru
    Check-Owner 'another administrator updates, in their own account' $p.ExitCode anna
    Check-Owner 'the same with install.ps1, which says so' (Install "$T\a") anna 4
    $code = Install "$T\a" '-TakeOver'
    Check-Owner 'and with -TakeOver' $code $env:USERNAME
    $code = As-Anna-With-Boss $setup $silent
    Check-Owner 'anna updates: it stays with the account that has it' $code $env:USERNAME

    # As setups before this one left it: anna started it, and boss got the sender
    Set-Content "$T\old.ps1" "Register-ScheduledTask -TaskName 'ETA sender' -Force -Action (Get-ScheduledTask -TaskName 'ETA sender').Actions[0] -Trigger (New-ScheduledTaskTrigger -AtLogOn -User boss) -Principal (New-ScheduledTaskPrincipal -UserId boss -LogonType S4U); Stop-Process -Name eta-send -Force; Start-ScheduledTask -TaskName 'ETA sender'"
    $null = As-Anna-With-Boss powershell "-NoProfile -ExecutionPolicy Bypass -File $T\old.ps1"
    Check-Owner 'before: the setup of an earlier version' 0 boss
    $code = As-Anna-With-Boss $setup $silent
    Check-Owner 'anna updates: the sender comes to her' $code anna

    $gone = New-ScheduledTaskPrincipal -UserId gone -LogonType Interactive
    Register-ScheduledTask -TaskName 'ETA sender' -Force -Action (Task).Actions[0] -Trigger (New-ScheduledTaskTrigger -AtLogOn -User gone) -Principal $gone | Out-Null
    Remove-LocalUser gone
    $code = Install "$T\a"
    Check-Owner 'the account that had it is deleted' $code $env:USERNAME
}

if ($fails) { Write-Host "windows_update_test $Part`: $fails failed"; exit 1 }
exit 0
