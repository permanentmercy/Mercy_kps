; Inno Setup script for MercyKPS Windows x64 Installer
; Invoked by scripts/release.ps1 with:
;   iscc /DMyAppVersion=3.0.0 /DMySourceDir=... /DMyOutputDir=... /DMyRepoRoot=... scripts/installer.iss

#ifndef MyAppVersion
  #define MyAppVersion "3.0.0"
#endif
#ifndef MySourceDir
  #define MySourceDir "..\dist\MercyKPS"
#endif
#ifndef MyOutputDir
  #define MyOutputDir "..\release-packages"
#endif
#ifndef MyRepoRoot
  #define MyRepoRoot ".."
#endif

[Setup]
AppId={{9A2D4F6E-3B7C-4D1A-8E5F-2C9B7A1E4D80}
AppName=MercyKPS
AppVersion={#MyAppVersion}
AppVerName=MercyKPS {#MyAppVersion}
AppPublisher=MercyKPS
AppPublisherURL=https://github.com/permanentmercy/Mercy_kps
AppSupportURL=https://github.com/permanentmercy/Mercy_kps/issues
AppUpdatesURL=https://github.com/permanentmercy/Mercy_kps/releases
DefaultDirName={autopf}\MercyKPS
DefaultGroupName=MercyKPS
DisableProgramGroupPage=yes
LicenseFile={#MyRepoRoot}\LICENSE
OutputDir={#MyOutputDir}
OutputBaseFilename=MercyKPS_{#MyAppVersion}_windows_x64_setup
SetupIconFile={#MyRepoRoot}\assets\icons\mercy_kps.ico
UninstallDisplayIcon={app}\MercyKPS.exe
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
CloseApplications=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#MySourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#MyRepoRoot}\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#MyRepoRoot}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#MyRepoRoot}\CHANGELOG.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#MyOutputDir}\RELEASE_NOTES.md"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist

[Icons]
Name: "{group}\MercyKPS"; Filename: "{app}\MercyKPS.exe"
Name: "{group}\{cm:UninstallProgram,MercyKPS}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\MercyKPS"; Filename: "{app}\MercyKPS.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\MercyKPS.exe"; Description: "{cm:LaunchProgram,MercyKPS}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: filesandordirs; Name: "{app}\logs"
Type: files; Name: "{app}\crash.txt"
