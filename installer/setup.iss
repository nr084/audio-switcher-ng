#ifndef ProductId
  #define ProductId "nr084.AudioSwitcherNg"
#endif
#ifndef StartLabel
  #define StartLabel "Audio Switcher"
#endif
#ifndef PreviousStartLabel
  #define PreviousStartLabel "Audio-Switcher-ng"
#endif
#define ProductMutex "Local\" + ProductId

[Setup]
AppId={#ProductId}
AppName=Audio-Switcher-ng
AppVersion={#AppVersion}
AppPublisher=nr084
AppPublisherURL=https://github.com/nr084/audio-switcher-ng
DefaultDirName={autopf}\Audio-Switcher-ng
DefaultGroupName={#StartLabel}
DisableProgramGroupPage=yes
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog commandline
UsedUserAreasWarning=no
SetupMutex={#ProductId}.Setup
AppMutex={code:GetAppMutex}
MinVersion=10.0
ArchitecturesAllowed={#Allowed}
#if AppArch != "x86"
ArchitecturesInstallIn64BitMode={#Allowed}
#endif
OutputBaseFilename=Audio-Switcher-ng-setup-{#AppArch}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
SetupIconFile={#AppIcon}
UninstallDisplayIcon={app}\Audio-Switcher-ng.exe
CloseApplications=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"

[Files]
Source: "{#AppBinary}"; DestDir: "{app}"; DestName: "Audio-Switcher-ng.exe"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#StartLabel}"; Filename: "{app}\Audio-Switcher-ng.exe"

[InstallDelete]
Type: files; Name: "{autoprograms}\{#PreviousStartLabel}.lnk"

#ifndef UpgradeFixture
[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "Audio-Switcher-ng"; Flags: uninsdeletevalue; Check: not IsAdminInstallMode

[Run]
Filename: "{app}\Audio-Switcher-ng.exe"; Description: "{cm:LaunchProgram,Audio-Switcher-ng}"; Flags: nowait postinstall skipifsilent
Filename: "{app}\Audio-Switcher-ng.exe"; Parameters: "--tray"; Flags: nowait skipifnotsilent runasoriginaluser; Check: IsManagedUpdate
#endif

[Code]
function IsManagedUpdate: Boolean;
begin
  Result := WizardSilent and (ExpandConstant('{param:AUDIOUPGRADE|0}') = '1');
end;

function GetAppMutex(Param: String): String;
begin
  Result := '{#ProductMutex}';
  if ExpandConstant('{param:AUDIOUPGRADE|0}') = '1' then
    Result := '';
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Attempt: Integer;
begin
  Result := '';
  if not IsManagedUpdate then exit;
  if CheckForMutexes('{#ProductMutex}') then
    Log('Audio Switcher update is waiting for the app to exit.');
  for Attempt := 1 to 100 do
  begin
    if not CheckForMutexes('{#ProductMutex}') then exit;
    Sleep(150);
  end;
  Result := FmtMessage(SetupMessage(msgSetupAppRunningError), ['Audio Switcher']);
end;
