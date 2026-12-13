#ifndef AppVersion
  #error AppVersion must be supplied by build-installer.bat.
#endif
#ifndef PackageDir
  #error PackageDir must be supplied by build-installer.bat.
#endif
#ifndef InstallerDir
  #error InstallerDir must be supplied by build-installer.bat.
#endif

#define AppName "Steam P2P Tunnel"
#define AppExeName "steam-tunnel.exe"
#define AppPublisher "TheLordn415"
#define AppURL "https://github.com/TheLordn415/SteamP2PTunnel"

[Setup]
AppId={{033FEDE9-F616-460B-9B2B-45C5C02804C4}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}
VersionInfoVersion={#AppVersion}
VersionInfoProductVersion={#AppVersion}
VersionInfoProductTextVersion={#AppVersion}
VersionInfoProductName={#AppName}
VersionInfoCompany={#AppPublisher}
VersionInfoDescription={#AppName} Installer
DefaultDirName={localappdata}\Programs\{#AppName}
DefaultGroupName={#AppName}
DisableDirPage=auto
UsePreviousAppDir=yes
PrivilegesRequired=lowest
MinVersion=10.0
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
AppMutex=Local\SteamNetworkLobby.Browser.480
CloseApplications=no
UninstallDisplayIcon={app}\{#AppExeName}
SetupIconFile=resources\windows\logo.ico
OutputDir={#InstallerDir}
OutputBaseFilename=Steam-P2P-Tunnel-{#AppVersion}-windows-x64-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"
Name: "ukrainian"; MessagesFile: "compiler:Languages\Ukrainian.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
; Runtime data is created by the application and is never registered with the uninstaller.
Source: "{#PackageDir}\{#AppExeName}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PackageDir}\steam_api64.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PackageDir}\steam_appid.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PackageDir}\config.example.json"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PackageDir}\host.bat"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PackageDir}\client.bat"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PackageDir}\LICENSE.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PackageDir}\LICENSES.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PackageDir}\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PackageDir}\USER-GUIDE.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PackageDir}\web\*"; DestDir: "{app}\web"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"
Name: "{userdesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent unchecked
