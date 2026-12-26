; Copyright (c) 2026 Greg
; Inno Setup script for Overwinlay.
; Build the app first (cmake --build build), then compile this file with Inno Setup 6:
;   ISCC.exe /DMyAppVersion=0.1.0 installer\overwinlay.iss
; Result: dist\Overwinlay-0.1.0-setup.exe
; /DMyAppVersion overrides the default version below and is used as is (the
; installer shows exactly what you pass, e.g. 1.0).
; /DMyAppVersionInfo is the numeric x.y.z value for the setup file's version
; info; it defaults to MyAppVersion.

#define MyAppName "Overwinlay"
#define MyAppExeName "overwinlay.exe"

#ifndef MyAppVersion
  #define MyAppVersion "0.1.0"
#endif

#ifndef MyAppVersionInfo
  #define MyAppVersionInfo MyAppVersion
#endif

[Setup]
AppId={{7D2E4C1A-9B6F-4E3D-8A5C-1F0B7E9D2A64}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppName}
VersionInfoVersion={#MyAppVersionInfo}
VersionInfoDescription=Overwinlay Setup
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
DisableDirPage=no
; The app keeps widgets, layout, and settings in the current user's %APPDATA% and
; enables autostart through HKCU, so a per-user install avoids elevation and keeps
; all user data in the same account. The user can still pick any folder.
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename={#MyAppName}-{#MyAppVersion}-setup
SetupIconFile=..\assets\app.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
SetupLogging=yes
; Local\Overwinlay.SingleInstance is created by main.cpp.
AppMutex=Local\Overwinlay.SingleInstance
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "autostart"; Description: "Start Overwinlay when I sign in"; GroupDescription: "Startup:"; Flags: unchecked
Name: "startmenu"; Description: "Create a Start Menu shortcut"; GroupDescription: "Shortcuts:"
Name: "desktop"; Description: "Create a desktop shortcut"; GroupDescription: "Shortcuts:"; Flags: unchecked

[Files]
Source: "..\build\overwinlay.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\WebView2Loader.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\web\*"; DestDir: "{app}\web"; Flags: ignoreversion recursesubdirs createallsubdirs
; samples\widgets next to the exe is used by SeedDefaultWidgets() if the user
; later removes the widgets folder.
Source: "..\build\samples\widgets\*"; DestDir: "{app}\samples\widgets"; Flags: ignoreversion recursesubdirs createallsubdirs
; Sample widgets go into the user's AppData. Existing files are kept so upgrades
; never overwrite edited widgets, and uninstall leaves user data in place.
Source: "..\build\samples\widgets\*"; DestDir: "{userappdata}\Overwinlay\widgets"; Flags: ignoreversion recursesubdirs createallsubdirs onlyifdoesntexist uninsneveruninstall

[Icons]
Name: "{group}\Overwinlay"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Comment: "Blurred widget overlay"; Tasks: startmenu
Name: "{group}\Uninstall Overwinlay"; Filename: "{uninstallexe}"; Tasks: startmenu
Name: "{userdesktop}\Overwinlay"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Comment: "Blurred widget overlay"; Tasks: desktop

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "Overwinlay"; ValueData: """{app}\{#MyAppExeName}"""; Flags: uninsdeletevalue; Tasks: autostart

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Launch Overwinlay"; Flags: nowait postinstall skipifsilent

[Code]
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  // The autostart entry may have been enabled from the app's settings after
  // installation, so the [Registry] uninstall flag alone is not enough.
  if CurUninstallStep = usUninstall then
    RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'Overwinlay');
end;
