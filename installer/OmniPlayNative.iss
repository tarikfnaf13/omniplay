; OmniPlay (native C++ edition) installer, Inno Setup 6.
; Build: ISCC /DAppVersion=1.0.0 installer\OmniPlayNative.iss   (after build.cmd)
; Same AppId and folder as OmniPlay 0.x (Python): installing over it keeps settings, saves, states, cheats,
; BIOS files and downloaded cores, which stay next to the program in the same formats.
; Ships the program only: no cores (downloaded on first use), no BIOS, no games, no personal data.

#ifndef AppVersion
  #define AppVersion "1.2.4"
#endif
#define AppName "OmniPlay"
#define AppPublisher "tarikfnaf13"
#define AppURL "https://github.com/tarikfnaf13/omniplay"
#define SourceDir "..\build\release\bin"

[Setup]
AppId={{8E4B7C1A-3D2F-4F6A-9B1E-0C5D7A2F6E31}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}
DefaultDirName={localappdata}\Programs\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir=Output
OutputBaseFilename=OmniPlay-Setup-{#AppVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
SetupIconFile=..\assets\omniplay.ico
WizardImageFile=wizard-side.bmp
WizardSmallImageFile=wizard-small.bmp
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\OmniPlay.exe
CloseApplications=yes
RestartApplications=no
UsePreviousAppDir=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible

[Languages]
Name: "turkish"; MessagesFile: "compiler:Languages\Turkish.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[InstallDelete]
; The Python edition's runtime folder is not needed any more.
Type: filesandordirs; Name: "{app}\_internal"

[Files]
Source: "{#SourceDir}\OmniPlayNative.exe"; DestDir: "{app}"; DestName: "OmniPlay.exe"; Flags: ignoreversion
Source: "{#SourceDir}\SDL3.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\assets\*"; DestDir: "{app}\assets"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Dirs]
Name: "{app}\cores"
Name: "{app}\system"
Name: "{app}\saves"
Name: "{app}\states"
Name: "{app}\cheats"

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\OmniPlay.exe"; WorkingDir: "{app}"
Name: "{group}\{cm:UninstallProgram,{#AppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\OmniPlay.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\OmniPlay.exe"; Description: "{cm:LaunchProgram,{#AppName}}"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent
; In-app update (F10): the app passes /RELAUNCH=1, so a silent install starts OmniPlay again.
Filename: "{app}\OmniPlay.exe"; WorkingDir: "{app}"; Flags: nowait; Check: RelaunchRequested

[Code]
function RelaunchRequested: Boolean;
begin
  Result := ExpandConstant('{param:RELAUNCH|0}') = '1';
end;
