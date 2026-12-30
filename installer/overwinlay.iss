; Copyright (c) 2026 Greg
; Скрипт Inno Setup для Overwinlay.
; Сначала соберите программу (cmake --build build), затем скомпилируйте этот файл в Inno Setup 6:
;   ISCC.exe /DMyAppVersion=0.1.0 installer\overwinlay.iss
; Результат: dist\Overwinlay-0.1.0-setup.exe
; /DMyAppVersion задаёт версию ниже и подставляется как есть (установщик
; покажет ровно то, что передали, например 1.0).
; /DMyAppVersionInfo задаёт числовую версию x.y.z для сведений о файле
; установщика; по умолчанию равна MyAppVersion.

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
VersionInfoDescription=Установка Overwinlay
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
DisableDirPage=no
; Программа хранит виджеты, раскладку и настройки в %APPDATA% текущего пользователя и
; включает автозапуск через HKCU, поэтому установка без прав администратора не требует
; повышения прав и оставляет все данные в одной учётной записи. Папку можно выбрать любую.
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
; Мьютекс Local\Overwinlay.SingleInstance создаётся в main.cpp.
AppMutex=Local\Overwinlay.SingleInstance
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"

[Tasks]
Name: "autostart"; Description: "Запускать Overwinlay при входе в систему"; GroupDescription: "Автозапуск:"; Flags: unchecked
Name: "startmenu"; Description: "Создать ярлык в меню «Пуск»"; GroupDescription: "Ярлыки:"
Name: "desktop"; Description: "Создать ярлык на рабочем столе"; GroupDescription: "Ярлыки:"; Flags: unchecked

[Files]
Source: "..\build\overwinlay.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\WebView2Loader.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\web\*"; DestDir: "{app}\web"; Flags: ignoreversion recursesubdirs createallsubdirs
; Папка samples\widgets рядом с exe нужна SeedDefaultWidgets(), если пользователь
; позже удалит папку виджетов.
Source: "..\build\samples\widgets\*"; DestDir: "{app}\samples\widgets"; Flags: ignoreversion recursesubdirs createallsubdirs
; Примеры виджетов копируются в %APPDATA% пользователя. Существующие файлы не трогаем,
; чтобы обновление не затирало изменённые виджеты, а удаление программы оставляло данные на месте.
Source: "..\build\samples\widgets\*"; DestDir: "{userappdata}\Overwinlay\widgets"; Flags: ignoreversion recursesubdirs createallsubdirs onlyifdoesntexist uninsneveruninstall

[Icons]
Name: "{group}\Overwinlay"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Comment: "Размытый оверлей с виджетами"; Tasks: startmenu
Name: "{group}\Удалить Overwinlay"; Filename: "{uninstallexe}"; Tasks: startmenu
Name: "{userdesktop}\Overwinlay"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Comment: "Размытый оверлей с виджетами"; Tasks: desktop

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "Overwinlay"; ValueData: """{app}\{#MyAppExeName}"""; Flags: uninsdeletevalue; Tasks: autostart

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Запустить Overwinlay"; Flags: nowait postinstall skipifsilent

[Code]
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  // Автозапуск могли включить в настройках программы уже после установки,
  // поэтому флага uninsdeletevalue в [Registry] недостаточно.
  if CurUninstallStep = usUninstall then
    RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'Overwinlay');
end;
