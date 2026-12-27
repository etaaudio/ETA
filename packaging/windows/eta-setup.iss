; ETA for Windows: the installer (the Speakers (ETA) driver is beta). SPDX-License-Identifier: MIT
; Built twice by packaging/windows-setup.sh (iscc /DVersion=<v> /DPayload=<the zip's folder>): the normal one has no
; driver and never asks for Windows' test mode; with /DDriver, <name>-tester-driver.exe, it has Speakers (ETA).
; It runs the zip's own install.ps1 and, to remove, uninstall.ps1: one way to install ETA, not two.
; Before anything is copied it asks which network adapter faces the receiver. The one with the driver first checks
; test signing (the driver is test-signed until it is attestation-signed: without it, install.ps1 leaves Speakers (ETA) out).
; Unattended:  ETA-<v>-windows-setup.exe /VERYSILENT /IFACE="Ethernet 2"   (/IFACE names the adapter)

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
; install.ps1 puts ETA in C:\Program Files\ETA; this is only where the uninstaller lives
DefaultDirName={commonpf}\ETA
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
Filename: "{commonpf}\ETA\eta-player.exe"; Description: "Open ETA Player"; Flags: postinstall nowait skipifsilent runasoriginaluser

[UninstallRun]
Filename: "powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{commonpf}\ETA\uninstall.ps1"""; \
  Flags: runhidden waituntilterminated; RunOnceId: "EtaUninstall"

[Code]
var
  IfacePage: TInputOptionWizardPage;
  Ifaces: TArrayOfString;
  HadDriver: Boolean;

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
{ Without test signing: ETA Direct (ASIO) only. A silent install goes ahead. }
function InitializeSetup(): Boolean;
begin
  Result := TestSigningOn() or
    (SuppressibleMsgBox('Windows is not in test-signing mode, so ETA installs without its Windows driver: choose ETA Direct as the ASIO output ' +
           'in a DAW or player, or play files in ETA Player. Speakers (ETA), for the rest of Windows, needs that driver, which is beta and test-signed.' + #13#10#13#10 +
           'To add Speakers (ETA) later: make a restore point, turn Secure Boot off in your PC''s firmware settings, ' +
           'run  bcdedit /set testsigning on  in an administrator Command Prompt, restart, and run this installer again.' + #13#10#13#10 +
           'Install ETA now?', mbConfirmation, MB_OKCANCEL, IDOK) = IDOK);
end;
#endif

{ The adapters eta-send can use: the name before " index " on each line of --list-interfaces. }
procedure ListInterfaces();
var
  OutFile, Line: String;
  Lines: TArrayOfString;
  I, P, Code: Integer;
begin
  ExtractTemporaryFile('eta-send.exe');
  OutFile := ExpandConstant('{tmp}\ifaces.txt');
  SetArrayLength(Ifaces, 0);
  if Exec(ExpandConstant('{cmd}'), '/C ""' + ExpandConstant('{tmp}\eta-send.exe') + '" --list-interfaces > "' + OutFile + '" 2>&1"',
          '', SW_HIDE, ewWaitUntilTerminated, Code) and LoadStringsFromFile(OutFile, Lines) then
    for I := 0 to GetArrayLength(Lines) - 1 do begin
      Line := Lines[I];
      P := Pos(' index ', Line);
      if (P > 0) and (Copy(Line, 1, 2) = '  ') then begin
        SetArrayLength(Ifaces, GetArrayLength(Ifaces) + 1);
        Ifaces[GetArrayLength(Ifaces) - 1] := Trim(Copy(Line, 1, P - 1));
        IfacePage.Add(Trim(Line));
      end;
    end;
end;

procedure InitializeWizard();
var
  Wanted: String;
  I: Integer;
begin
  IfacePage := CreateInputOptionPage(wpLicense, 'Network', 'Which network adapter faces the ETA receiver?',
    'ETA sends on this adapter. Wired Ethernet is best. To change it later, run this installer again.', True, False);
  ListInterfaces();
  if GetArrayLength(Ifaces) > 0 then IfacePage.SelectedValueIndex := 0;
  Wanted := ExpandConstant('{param:IFACE|}');   { /IFACE="Ethernet 2": that adapter, for unattended installs }
  for I := 0 to GetArrayLength(Ifaces) - 1 do
    if CompareText(Ifaces[I], Wanted) = 0 then IfacePage.SelectedValueIndex := I;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = IfacePage.ID) and (GetArrayLength(Ifaces) = 0) then begin
    MsgBox('eta-send found no network adapters. Check that IPv6 is on for the adapter facing the receiver.', mbError, MB_OK);
    Result := False;
  end;
end;

{ install.ps1 from the extracted zip: copies to C:\Program Files\ETA, adds ETA Direct and (if it is in here, and test signing is on) Speakers (ETA), starts eta-send at logon. }
procedure CurStepChanged(CurStep: TSetupStep);
var
  Code: Integer;
  Iface: String;
begin
  if CurStep <> ssPostInstall then Exit;
  if GetArrayLength(Ifaces) = 0 then begin   { unattended: the wizard's own check never ran }
    SuppressibleMsgBox('eta-send found no network adapters, so ETA was not set up.', mbError, MB_OK, IDOK);
    Exit;
  end;
  Iface := Ifaces[IfacePage.SelectedValueIndex];
  WizardForm.StatusLabel.Caption := 'Adding ETA''s audio devices and starting eta-send...';
  if not Exec('powershell.exe', '-NoProfile -ExecutionPolicy Bypass -File "' + ExpandConstant('{tmp}\eta\install.ps1') +
              '" -Interface "' + Iface + '"', '', SW_HIDE, ewWaitUntilTerminated, Code) then Code := 1;
  if Code = 2 then
    SuppressibleMsgBox('ETA was not updated: eta-tui, its status screen in a terminal window, is open.' + #13#10 +
           'Close it, then run this installer again.', mbError, MB_OK, IDOK)
  else if Code = 3 then begin   { installed. Not NeedRestart(): Setup calls that before this step }
    if not WizardSilent() then
      MsgBox('ETA is installed. Restart Windows to finish: Speakers (ETA) starts after the restart.', mbInformation, MB_OK);
  end
  else if Code <> 0 then
    SuppressibleMsgBox('install.ps1 stopped (exit ' + IntToStr(Code) + '). To see why, run it in an administrator PowerShell:' + #13#10 +
           'powershell -ExecutionPolicy Bypass -File install.ps1 -Interface "' + Iface + '"' + #13#10 +
           'from the zip of this release.', mbError, MB_OK, IDOK);
end;

{ After uninstall, if Speakers (ETA) was installed: test signing lets any test-signed driver load, so offer to turn it back off.
  A silent uninstall answers No: boot settings are never changed unattended. }
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Code: Integer;
begin
  if CurUninstallStep = usUninstall then HadDriver := RegValueExists(HKLM, 'SOFTWARE\ETA', 'DriverCert');   { uninstall.ps1 removes it }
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
