#ifndef PackageVersion
  #define PackageVersion "1.2.0"
#endif
#ifndef BinaryPath
  #define BinaryPath "..\build\Release\UnderTheRug.exe"
#endif
#define ProductPublisher "Under the Rug Windows contributors"
#define ProductURL "https://github.com/Troydavis06/under-the-rug-windows"
#define ProductId "B7D5EE11-D677-4B8D-9215-D6EC4EEB3105"

[Setup]
AppId={{{#ProductId}}
AppName=Road Rug
AppVersion={#PackageVersion}
AppVerName=Road Rug {#PackageVersion}
AppPublisher={#ProductPublisher}
AppPublisherURL={#ProductURL}
AppSupportURL={#ProductURL}/issues
AppUpdatesURL={#ProductURL}/releases
VersionInfoVersion={#PackageVersion}
VersionInfoProductVersion={#PackageVersion}
VersionInfoDescription=Road Rug Windows Installer
VersionInfoCompany={#ProductPublisher}
VersionInfoCopyright=Copyright (c) 2026 Under the Rug Windows contributors
DefaultDirName={localappdata}\Programs\UnderTheRug
DefaultGroupName=Road Rug
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
SetupArchitecture=x64
ArchitecturesAllowed=x64compatible
MinVersion=10.0
SetupIconFile=..\src\win\rug.ico
UninstallDisplayIcon={app}\UnderTheRug.exe
UninstallDisplayName=Road Rug
OutputDir=..\dist
OutputBaseFilename=RoadRug-Setup-{#PackageVersion}-x64
WizardStyle=modern dynamic
Compression=lzma2/max
SolidCompression=yes
CloseApplications=yes
CloseApplicationsFilter=UnderTheRug.exe
RestartApplications=no

[Tasks]
Name: "startup"; Description: "Launch Road Rug at Windows sign-in"; Flags: unchecked
Name: "desktopicon"; Description: "Create a desktop shortcut"; Flags: unchecked

[Files]
Source: "{#BinaryPath}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{userprograms}\Road Rug\Road Rug"; Filename: "{app}\UnderTheRug.exe"; Parameters: "--settings"; WorkingDir: "{app}"

[Run]
Filename: "{app}\UnderTheRug.exe"; Description: "Launch Road Rug"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent runasoriginaluser

[Code]
const
  UninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{{#ProductId}}_is1';

var
  TasksInitialized, RequestedTaskFailed, PurgeSettings: Boolean;
  PreserveStartupOnSilentUpgrade: Boolean;

function InstalledExe: String;
begin
  Result := ExpandConstant('{app}\UnderTheRug.exe');
end;

function AppCommand(const Command: String; var ExitCode: Integer): Boolean;
begin
  Result := Exec(InstalledExe, Command, ExpandConstant('{app}'), SW_HIDE, ewWaitUntilTerminated, ExitCode);
end;

function HasArgument(const Prefix: String): Boolean;
var
  Index: Integer;
begin
  Result := True;
  for Index := 1 to ParamCount do
    if (CompareText(ParamStr(Index), Prefix) = 0) or
      ((Prefix[Length(Prefix)] = '=') and (CompareText(Copy(ParamStr(Index), 1, Length(Prefix)), Prefix) = 0))
      then exit;
  Result := False;
end;

function PreviousInstallHere: Boolean;
var
  Previous: String;
begin
  Result := RegQueryStringValue(HKCU, UninstallKey, 'InstallLocation', Previous);
  if Result then
    Result := (CompareText(AddBackslash(Previous), AddBackslash(ExpandConstant('{app}'))) = 0) and
      FileExists(InstalledExe);
end;

procedure CurPageChanged(Page: Integer);
var
  ExitCode: Integer;
  Tasks: String;
begin
  if (Page <> wpSelectTasks) or TasksInitialized then exit;
  TasksInitialized := True;
  if WizardSilent or HasArgument('/TASKS=') or HasArgument('/MERGETASKS=') or not PreviousInstallHere then exit;
  if not AppCommand('--startup-state', ExitCode) then exit;
  if ExitCode = 1 then exit;
  Tasks := '';
  if WizardIsTaskSelected('desktopicon') then Tasks := 'desktopicon';
  if ExitCode = 0 then begin
    if Tasks <> '' then Tasks := Tasks + ',';
    Tasks := Tasks + 'startup';
  end;
  WizardSelectTasks(Tasks);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  PreserveStartupOnSilentUpgrade := WizardSilent and not HasArgument('/TASKS=') and
    not HasArgument('/MERGETASKS=') and PreviousInstallHere;
end;

procedure ConfigureShortcut(const EnableCommand, DisableCommand, LabelText: String; Enabled: Boolean);
var
  Command: String;
  ExitCode: Integer;
begin
  if Enabled then Command := EnableCommand else Command := DisableCommand;
  if not AppCommand(Command, ExitCode) or (ExitCode <> 0) then begin
    RequestedTaskFailed := True;
    Log('Road Rug could not configure ' + LabelText + '.');
    SuppressibleMsgBox('Road Rug was installed, but could not configure ' + LabelText +
      '. Check for a conflicting shortcut or restricted folder.', mbError, MB_OK, IDOK);
  end;
end;

procedure CurStepChanged(Step: TSetupStep);
begin
  if Step <> ssPostInstall then exit;
  if not PreserveStartupOnSilentUpgrade then
    ConfigureShortcut('--enable-startup', '--disable-startup', 'Windows startup', WizardIsTaskSelected('startup'));
  ConfigureShortcut('--enable-desktop-shortcut', '--disable-desktop-shortcut',
    'the desktop shortcut', WizardIsTaskSelected('desktopicon'));
end;

function GetCustomSetupExitCode: Integer;
begin
  if RequestedTaskFailed then Result := 10 else Result := 0;
end;

function InitializeUninstall: Boolean;
var
  ExitCode: Integer;
begin
  Result := not FileExists(InstalledExe) or (AppCommand('--quit-installed', ExitCode) and (ExitCode = 0));
  if not Result then begin
    SuppressibleMsgBox('Close Road Rug before uninstalling so it can save your configuration.',
      mbError, MB_OK, IDOK);
    exit;
  end;
  PurgeSettings := HasArgument('/PURGESETTINGS');
  if not PurgeSettings and not UninstallSilent then
    PurgeSettings := MsgBox('Remove Road Rug preferences and saved layouts from this Windows account?' + #13#10 +
      'Choose No to keep your configuration for a future installation.',
      mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES;
end;

procedure RemoveInstalledState(const Command, LabelText: String);
var
  ExitCode: Integer;
begin
  if AppCommand(Command, ExitCode) and (ExitCode = 0) then exit;
  Log('Road Rug could not remove ' + LabelText + '.');
  SuppressibleMsgBox('Road Rug could not remove ' + LabelText + '.',
    mbError, MB_OK, IDOK);
end;

procedure CurUninstallStepChanged(Step: TUninstallStep);
begin
  if (Step <> usUninstall) or not FileExists(InstalledExe) then exit;
  RemoveInstalledState('--disable-startup', 'its Windows startup registration');
  RemoveInstalledState('--disable-desktop-shortcut', 'its desktop shortcut');
  if PurgeSettings then RemoveInstalledState('--remove-settings', 'its saved preferences and layouts');
end;
