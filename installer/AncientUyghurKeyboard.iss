; AncientUyghurKeyboard.iss — Inno Setup installer script.
;
; Builds AncientUyghurKeyboard_Setup.exe. Supports per-user and per-machine
; installs, silent install/uninstall, previous-version detection, bundled
; Qocho Old Uyghur v1.002 font installation, and clean upgrades. User
; configuration and layouts live in %APPDATA% and are never deleted by
; (un)install, so settings and custom layouts survive upgrades and removal.
;
; Build:  iscc /DAppVersion=1.2.1 /DSourceDir=..\dist installer\AncientUyghurKeyboard.iss

#ifndef AppVersion
  #define AppVersion "1.2.1"
#endif
#ifndef SourceDir
  #define SourceDir "..\dist"
#endif

#define AppName "Ancient Uyghur Keyboard"
#define AppExeName "AncientUyghurKeyboard.exe"
#define DesignerExeName "AncientUyghurDesigner.exe"
#define TsfDllName "AncientUyghurTsf.dll"
#define AppPublisher "Ancient Uyghur Keyboard Project"
#define AppURL "https://github.com/ozgur05/AncientUyghurKeyboard"

[Setup]
; A stable AppId ties versions together so upgrades are detected. Do not change.
AppId={{7E4C7B1A-2F3D-4C7E-9A11-0A1B2C3D4E5F}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}
VersionInfoVersion={#AppVersion}

; Install location + upgrade behavior.
DefaultDirName={autopf}\AncientUyghurKeyboard
DefaultGroupName={#AppName}
UsePreviousAppDir=yes
DisableProgramGroupPage=yes
AllowNoIcons=yes

; Per-user or per-machine: default to lowest privileges; the user (or the
; command line) can elevate to an all-users install.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog commandline

; Close a running instance during upgrade (matches the app's CreateMutex name).
AppMutex=AncientUyghurKeyboard_SingleInstance
CloseApplications=yes
RestartApplications=no

; Output & branding.
OutputDir=Output
OutputBaseFilename=AncientUyghurKeyboard_Setup
SetupIconFile=..\src\app.ico
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
UninstallDisplayIcon={app}\{#AppExeName}
LicenseFile={#SourceDir}\LICENSE

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "startupicon"; Description: "Start Ancient Uyghur Keyboard automatically when I sign in"; GroupDescription: "Startup:"; Flags: unchecked
Name: "installfont"; Description: "Install Qocho Old Uyghur Regular v1.002 font (recommended)"; GroupDescription: "Fonts:"

[Files]
Source: "{#SourceDir}\{#AppExeName}";      DestDir: "{app}";         Flags: ignoreversion
Source: "{#SourceDir}\{#DesignerExeName}"; DestDir: "{app}";         Flags: ignoreversion
Source: "{#SourceDir}\{#TsfDllName}";      DestDir: "{app}";         Flags: ignoreversion
Source: "{#SourceDir}\layouts\*";          DestDir: "{app}\layouts"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#SourceDir}\fonts\*";            DestDir: "{app}\fonts";   Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#SourceDir}\fonts\QochoOldUyghur-Regular.ttf"; DestDir: "{autofonts}"; FontInstall: "Qocho Old Uyghur"; Tasks: installfont; Flags: ignoreversion uninsneveruninstall
Source: "{#SourceDir}\LICENSE";            DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "{#SourceDir}\README.md";          DestDir: "{app}"; DestName: "README.md";   Flags: ignoreversion

[Icons]
Name: "{group}\{#AppName}";                 Filename: "{app}\{#AppExeName}"
Name: "{group}\{#AppName} Layout Designer"; Filename: "{app}\{#DesignerExeName}"
Name: "{group}\{cm:UninstallProgram,{#AppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}";           Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Registry]
; Share the tray menu's per-user setting. The task remains optional.
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "AncientUyghurKeyboard"; ValueData: """{app}\{#AppExeName}"""; Tasks: startupicon

[InstallDelete]
Type: files; Name: "{userstartup}\{#AppName}.lnk"; Check: IsOurLegacyShortcut

[Run]
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
; If an elevated install registered the optional TSF DLL, unregister it cleanly.
Filename: "{sys}\regsvr32.exe"; Parameters: "/u /s ""{app}\{#TsfDllName}"""; Flags: runhidden; RunOnceId: "UnregisterAukTsf"; Check: IsOurRegisteredTsf

; NOTE: no [UninstallDelete]. User data under %APPDATA%\AncientUyghurKeyboard
; (config.ini, app.log, installed_version.txt, user layouts) is intentionally
; left in place so settings and custom layouts survive uninstall/reinstall.

[Code]
function IsOurLegacyShortcut: Boolean;
var
  Path: String;
  Shell, Link: Variant;
begin
  Result := False;
  Path := ExpandConstant('{userstartup}\{#AppName}.lnk');
  if not FileExists(Path) then Exit;
  try
    Shell := CreateOleObject('WScript.Shell');
    Link := Shell.CreateShortcut(Path);
    Result := CompareText(Link.TargetPath, ExpandConstant('{app}\{#AppExeName}')) = 0;
  except
    Log('Could not verify the target of the old startup shortcut. Leaving it in place.');
  end;
end;

function IsOurRegisteredTsf: Boolean;
var
  RegisteredPath: String;
begin
  Result := IsAdminInstallMode and
    RegQueryStringValue(HKCR, 'CLSID\{9A3B2C1D-4E5F-4A6B-8C7D-0E1F2A3B4C5D}\InprocServer32',
                        '', RegisteredPath) and
    (CompareText(RegisteredPath, ExpandConstant('{app}\{#TsfDllName}')) = 0);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Command: String;
  RunKey: String;
begin
  if CurUninstallStep <> usUninstall then Exit;
  RunKey := 'Software\Microsoft\Windows\CurrentVersion\Run';
  if RegQueryStringValue(HKCU, RunKey, 'AncientUyghurKeyboard', Command) and
     (CompareText(Command, ExpandConstant('"{app}\{#AppExeName}"')) = 0) then
    RegDeleteValue(HKCU, RunKey, 'AncientUyghurKeyboard');
end;
