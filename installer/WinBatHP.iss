; WinBatHP installer (Inno Setup 6.3+ or 7).
;
; One installer for both architectures: installs the native Arm64 build on
; Arm64 Windows and the x64 build everywhere else. The uninstaller is created
; automatically and appears in Settings > Apps.
;
; Build (CI does this; see .github/workflows/build.yml):
;   ISCC.exe /DAppVersion=0.1.0 /DBinDir=..\dist /DRepoUrl=https://github.com/DEFChing/WinBatHP installer\WinBatHP.iss
; BinDir must contain WinBatHP-x64.exe and WinBatHP-ARM64.exe.

#ifndef AppVersion
  #error Pass the version, e.g. /DAppVersion=0.1.0 (from the VERSION file)
#endif
#ifndef BinDir
  #define BinDir "..\dist"
#endif
#ifndef RepoUrl
  #define RepoUrl "https://github.com"
#endif

#define AppName "WinBatHP"
#define AppExe "WinBatHP.exe"
#define MainWindowClass "WinBatHP.Main"
#define RunKey "Software\Microsoft\Windows\CurrentVersion\Run"

[Setup]
; Never change AppId: Windows uses it to recognise upgrades and the uninstall entry.
AppId={{6C1F4E2B-9A3D-4F58-B7E1-2D84C0A95F37}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=DEFChing
AppPublisherURL={#RepoUrl}
AppSupportURL={#RepoUrl}/issues
AppUpdatesURL={#RepoUrl}/releases
AppCopyright=Copyright (c) 2026 DEFChing

; Per-machine install into Program Files: admin is needed once to install, and
; afterwards only admins can modify the exe. The folder can't be changed, so
; the app always lives in this protected location.
PrivilegesRequired=admin
DefaultDirName={autopf}\{#AppName}
DisableDirPage=yes
DisableProgramGroupPage=yes

; 64-bit only: x64 PCs, and Arm64 PCs (Windows 10 and 11).
ArchitecturesAllowed=x64compatible or arm64
ArchitecturesInstallIn64BitMode=x64compatible or arm64
; Windows 10 version 1809 or later (matches NTDDI_VERSION in CMakeLists.txt).
MinVersion=10.0.17763

LicenseFile=..\LICENSE
SetupIconFile=..\res\app.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
OutputDir={#BinDir}
OutputBaseFilename={#AppName}-Setup-{#AppVersion}

VersionInfoVersion={#AppVersion}
VersionInfoProductName={#AppName}
VersionInfoProductVersion={#AppVersion}
VersionInfoCompany=DEFChing
VersionInfoDescription={#AppName} Setup
VersionInfoCopyright=Copyright (c) 2026 DEFChing

; Ask Windows' Restart Manager to close a running copy before replacing files
; (the app exits on WM_ENDSESSION). Don't relaunch automatically: the
; "Launch WinBatHP" checkbox on the last page does that, without admin rights.
CloseApplications=yes
RestartApplications=no

; The optional "Start with Windows" task deliberately writes to HKCU (the
; same per-user value the app's own menu toggle uses).
UsedUserAreasWarning=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "startmenuicon"; Description: "Create a &Start menu shortcut"; GroupDescription: "Shortcuts:"
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Shortcuts:"; Flags: unchecked
; SignPath requires warning users before changing system configuration, so
; the description says exactly what this option changes.
Name: "startup"; Description: "Start WinBatHP when I sign in to Windows (adds a per-user startup entry; you can turn this off later from the tray icon's menu)"; GroupDescription: "Startup:"

[Files]
Source: "{#BinDir}\WinBatHP-x64.exe";   DestDir: "{app}"; DestName: "{#AppExe}"; Check: not IsArm64; Flags: ignoreversion
Source: "{#BinDir}\WinBatHP-ARM64.exe"; DestDir: "{app}"; DestName: "{#AppExe}"; Check: IsArm64;     Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: startmenuicon
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Registry]
; Quoted path, identical to what the app writes itself, so the tray menu's
; "Start with Windows" checkmark matches.
Root: HKCU; Subkey: "{#RunKey}"; ValueType: string; ValueName: "{#AppName}"; ValueData: """{app}\{#AppExe}"""; Tasks: startup; Flags: uninsdeletevalue

[Run]
; runasoriginaluser: start the app as the normal user, never elevated, even
; though Setup itself runs as admin.
Filename: "{app}\{#AppExe}"; Description: "Launch {#AppName}"; Flags: nowait postinstall skipifsilent runasoriginaluser

[Code]
const
  WM_CLOSE = $0010;

// Politely closes a running copy (it removes its tray icon and exits on
// WM_CLOSE), waiting up to 5 seconds.
procedure CloseRunningApp();
var
  Wnd: HWND;
  I: Integer;
begin
  Wnd := FindWindowByClassName('{#MainWindowClass}');
  if Wnd = 0 then
    Exit;
  PostMessage(Wnd, WM_CLOSE, 0, 0);
  for I := 1 to 50 do
  begin
    Sleep(100);
    if FindWindowByClassName('{#MainWindowClass}') = 0 then
      Exit;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  CloseRunningApp();
  Result := '';
end;

function InitializeUninstall(): Boolean;
begin
  CloseRunningApp();
  Result := True;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  // Also remove the startup entry if it was turned on later from the tray
  // menu (the [Registry] entry above only covers the install-time option).
  if CurUninstallStep = usPostUninstall then
    RegDeleteValue(HKEY_CURRENT_USER, '{#RunKey}', '{#AppName}');
end;
