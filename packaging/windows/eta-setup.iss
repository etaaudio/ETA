; ETA for Windows: the installer (the Speakers (ETA) driver is beta). SPDX-License-Identifier: MIT
; Built twice by packaging/windows-setup.sh (iscc /DVersion=<v> /DPayload=<the zip's folder>): the normal one has no
; driver and never asks for Windows' test mode; with /DDriver, <name>-tester-driver.exe, it has Speakers (ETA).
; It runs the zip's own install.ps1 and, to remove, uninstall.ps1: one way to install ETA, not two.
; It doesn't ask for a network: eta-send uses Windows' own, or another one where the receiver answers. The one with the driver first checks
; for Windows 11 and test signing (the driver is test-signed until it is attestation-signed: without them, install.ps1 leaves Speakers (ETA) out).
; Unattended:  ETA-<v>-windows-setup.exe /VERYSILENT /IFACE="Ethernet 2"   (/IFACE: always this adapter)
; Exit codes: 0 installed; 101 install.ps1 stopped before the end; 102 nothing was changed, as eta-tui is open;
; Inno Setup's own (1 to 8; 2 and 5: cancelled). get-eta.ps1 puts them into words.

#ifndef Version
  #define Version "0.0.0"
#endif
#ifdef Driver
  #define Suffix "-tester-driver"
#else
  #define Suffix ""
#endif
#ifndef Payload
  #error Pass /DPayload=<folder with eta-send.exe and install.ps1, and driver\ with /DDriver>
#endif

[Setup]
AppId={{09B5D621-EEBB-4389-A6E3-41645CB980A9}
AppName=ETA
AppVersion={#Version}
AppPublisher=ETA Audio LLC
AppPublisherURL=https://github.com/etaaudio/ETA
; Only install.ps1 makes C:\Program Files\ETA. The setup would make it first, and leave it there empty when install.ps1 stops
CreateAppDir=no
DisableDirPage=yes
DisableProgramGroupPage=yes
UninstallFilesDir={commonappdata}\ETA Setup
UninstallDisplayName=ETA {#Version}
UninstallDisplayIcon={sys}\mmsys.cpl
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputBaseFilename=ETA-{#Version}-windows-setup{#Suffix}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
LicenseFile={#Payload}\LICENSE

[Files]
Source: "{#Payload}\*"; DestDir: "{tmp}\eta"; Flags: recursesubdirs ignoreversion deleteafterinstall

[Run]
; ETA Player as the user who ran setup, not as the administrator setup runs as
Filename: "{commonpf}\ETA\eta-player.exe"; Description: "Open ETA Player"; Flags: postinstall nowait skipifsilent runasoriginaluser; Check: Installed

[UninstallRun]
Filename: "powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{commonpf}\ETA\uninstall.ps1"""; \
  Flags: runhidden waituntilterminated; RunOnceId: "EtaUninstall"

[Code]
var
  HadDriver: Boolean;
  Failed: Integer;   { 0, or the exit code that says why ETA isn't installed }

{ Without PSModulePath, Windows PowerShell finds its own commands. Started from PowerShell 7 (get-eta.ps1 too) this program
  has that one's folders in it, whose commands Windows PowerShell can't load. 0: remove it. }
function SetEnvironmentVariable(Name: String; Value: LongInt): Boolean;
  external 'SetEnvironmentVariableW@kernel32.dll stdcall';

function TestSigningOn(): Boolean;
var
  OutFile: String;
  Lines: TArrayOfString;
  I, Code: Integer;
begin
  Result := False;
  OutFile := ExpandConstant('{tmp}\bcdedit.txt');
  if Exec(ExpandConstant('{cmd}'), '/C bcdedit /enum {current} > "' + OutFile + '"', '', SW_HIDE, ewWaitUntilTerminated, Code)
     and LoadStringsFromFile(OutFile, Lines) then
    for I := 0 to GetArrayLength(Lines) - 1 do
      if (Pos('testsigning', Lowercase(Lines[I])) > 0) and (Pos('yes', Lowercase(Lines[I])) > 0) then Result := True;
end;

#ifdef Driver
{ Before Windows 11, or without test signing: ETA Direct (ASIO) only. A silent install goes ahead. }
function InitializeSetup(): Boolean;
begin
  if (GetWindowsVersion and $FFFF) < 22000 then   { the build that the driver's .inf asks for }
    Result := SuppressibleMsgBox('Speakers (ETA), the beta driver in this installer, needs Windows 11, and this Windows is older. ETA installs without it: ' +
           'choose ETA Direct as the ASIO output in a DAW or player, or play files in ETA Player.' + #13#10#13#10 +
           'Install ETA now?', mbConfirmation, MB_OKCANCEL, IDOK) = IDOK
  else
    Result := TestSigningOn() or
      (SuppressibleMsgBox('Windows is not in test-signing mode, so ETA installs without its Windows driver: choose ETA Direct as the ASIO output ' +
           'in a DAW or player, or play files in ETA Player. Speakers (ETA), for the rest of Windows, needs that driver, which is beta and test-signed.' + #13#10#13#10 +
           'To add Speakers (ETA) later: make a restore point, turn Secure Boot off in your PC''s firmware settings, ' +
           'run  bcdedit /set testsigning on  in an administrator Command Prompt, restart, and run this installer again.' + #13#10#13#10 +
           'Install ETA now?', mbConfirmation, MB_OKCANCEL, IDOK) = IDOK);
end;
#endif

{ install.ps1 from the extracted zip: copies to C:\Program Files\ETA, adds ETA Direct and (if it is in here, on Windows 11 with test signing on) Speakers (ETA), starts eta-send at logon. }
function Install(Iface, Options: String): Integer;
begin
  if not Exec('powershell.exe', '-NoProfile -ExecutionPolicy Bypass -File "' + ExpandConstant('{tmp}\eta\install.ps1') +
              '" -Interface "' + Iface + '"' + Options, '', SW_HIDE, ewWaitUntilTerminated, Result) then Result := 1;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Code: Integer;
  Iface: String;
begin
  if CurStep <> ssPostInstall then Exit;
  Iface := ExpandConstant('{param:IFACE|auto}');
  WizardForm.StatusLabel.Caption := 'Adding ETA''s audio devices and starting eta-send...';
  SetEnvironmentVariable('PSModulePath', 0);
  Code := Install(Iface, '');
  if (Code = 4) or (Code = 7) then begin   { installed; + 4: the sender stays with another account. A silent install leaves it there }
    if SuppressibleMsgBox('ETA is installed, but another account on this PC has its sender, and ETA Player works in that account only.' + #13#10#13#10 +
           'Move it to your account? ETA Player then stops working in the other one.', mbConfirmation, MB_YESNO, IDNO) = IDYES then Code := Install(Iface, ' -TakeOver')
    else Code := Code - 4;
  end;
  if Code = 2 then begin
    Failed := 102;
    SuppressibleMsgBox('ETA was not updated: eta-tui, its status screen in a terminal window, is open.' + #13#10 +
           'Close it, then run this installer again.', mbError, MB_OK, IDOK);
  end
  else if Code = 3 then begin   { installed. Not NeedRestart(): Setup calls that before this step }
    if not WizardSilent() then
      MsgBox('ETA is installed. Restart Windows to finish: Speakers (ETA) starts after the restart.', mbInformation, MB_OK);
  end
  else if Code <> 0 then begin
    Failed := 101;
    SuppressibleMsgBox('install.ps1 stopped (exit ' + IntToStr(Code) + '). To see why, run it in an administrator PowerShell:' + #13#10 +
           'powershell -ExecutionPolicy Bypass -File install.ps1 -Interface "' + Iface + '"' + #13#10 +
           'from the zip of this release.', mbError, MB_OK, IDOK);
  end;
end;

{ Setup did its own part, and would call that a success: exit code 0, and a last page that says ETA is installed. }
function GetCustomSetupExitCode(): Integer;
begin
  Result := Failed;
end;

function Installed(): Boolean;
begin
  Result := Failed = 0;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if (CurPageID <> wpFinished) or Installed() then Exit;
  WizardForm.FinishedHeadingLabel.Caption := 'The setup did not finish';
  WizardForm.FinishedLabel.Caption := 'ETA was not installed or updated, or only in part. The message before this page said what to do.';
end;

{ After uninstall, if Speakers (ETA) was installed: test signing lets any test-signed driver load, so offer to turn it back off.
  A silent uninstall answers No: boot settings are never changed unattended. }
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Code: Integer;
begin
  if CurUninstallStep = usUninstall then begin
    HadDriver := RegValueExists(HKLM, 'SOFTWARE\ETA', 'DriverCert');   { uninstall.ps1 removes it }
    SetEnvironmentVariable('PSModulePath', 0);
  end;
  if (CurUninstallStep <> usPostUninstall) or not HadDriver or not TestSigningOn() then Exit;
  if SuppressibleMsgBox('ETA is removed. Windows is still in test-signing mode, which lets any test-signed driver load.' + #13#10#13#10 +
         'Turn test signing off now? Choose No if another driver you use needs it.', mbConfirmation, MB_YESNO, IDNO) <> IDYES then Exit;
  if Exec(ExpandConstant('{cmd}'), '/C bcdedit /set testsigning off', '', SW_HIDE, ewWaitUntilTerminated, Code) and (Code = 0) then
    SuppressibleMsgBox('Test signing is off from the next restart. You can then turn Secure Boot back on in your PC''s firmware settings.',
           mbInformation, MB_OK, IDOK)
  else
    SuppressibleMsgBox('bcdedit could not turn test signing off (exit ' + IntToStr(Code) + '). In an administrator Command Prompt:' + #13#10 +
           'bcdedit /set testsigning off', mbError, MB_OK, IDOK);
end;
