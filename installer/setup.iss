[Setup]
AppId=nr084.AudioSwitcherNg
AppName=Audio-Switcher-ng
AppVersion={#AppVersion}
AppPublisher=nr084
AppPublisherURL=https://github.com/nr084/audio-switcher-ng
DefaultDirName={autopf}\Audio-Switcher-ng
DefaultGroupName=Audio-Switcher-ng
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog commandline
UsedUserAreasWarning=no
SetupMutex=nr084.AudioSwitcherNg.Setup
AppMutex=Local\nr084.AudioSwitcherNg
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
Name: "{autoprograms}\Audio-Switcher-ng"; Filename: "{app}\Audio-Switcher-ng.exe"

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "Audio-Switcher-ng"; Flags: uninsdeletevalue; Check: not IsAdminInstallMode

[Run]
Filename: "{app}\Audio-Switcher-ng.exe"; Description: "{cm:LaunchProgram,Audio-Switcher-ng}"; Flags: nowait postinstall skipifsilent
