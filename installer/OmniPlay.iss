; OmniPlay installer (Inno Setup 6)
; Builds OmniPlay-Setup-<version>.exe from the PyInstaller output in ..\dist\OmniPlay.
; Ships the program only: no emulator cores (downloaded on first use from the libretro
; buildbot), no BIOS files, no games, no personal data (saves, cheats, settings).

#define AppName "OmniPlay"
#define AppVersion "0.3.0"
#define AppPublisher "tarikfnaf13"
#define AppURL "https://github.com/tarikfnaf13"
#define SourceDir "..\dist\OmniPlay"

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
; Per-user install: no administrator rights needed, and the program can write its
; saves and settings next to itself.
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
; Updates: a newer setup with the same AppId installs over the old one; a running
; OmniPlay is closed first (the in-app updater starts the setup and quits).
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

[Files]
Source: "{#SourceDir}\OmniPlay.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\_internal\*"; DestDir: "{app}\_internal"; Flags: ignoreversion recursesubdirs createallsubdirs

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

; Saves, cheats, settings and downloaded cores are created after install, so the
; uninstaller leaves them in place unless the user deletes the folder.
