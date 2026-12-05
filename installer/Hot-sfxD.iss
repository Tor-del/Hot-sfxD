#ifndef PluginVersion
  #error PluginVersion must be supplied by the build script.
#endif
#ifndef StagingDir
  #error StagingDir must be supplied by the build script.
#endif

[Setup]
AppId={{EF58E31F-6E85-4AF0-BB23-1697DA94AB23}
AppName=Hot sfxD
AppVersion={#PluginVersion}
AppPublisher=Tor-del
AppPublisherURL=https://github.com/Tor-del/Hot-sfxD
AppSupportURL=https://github.com/Tor-del/Hot-sfxD/issues
AppUpdatesURL=https://github.com/Tor-del/Hot-sfxD/releases
DefaultDirName={commonappdata}\obs-studio\plugins\hot-sfxd
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputBaseFilename=Hot-sfxD-{#PluginVersion}-Windows-x64-Setup
Compression=lzma2
SolidCompression=yes
CloseApplications=yes
CloseApplicationsFilter=hot-sfxd.dll
RestartApplications=no
LicenseFile=..\LICENSE
VersionInfoVersion={#PluginVersion}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"

[Files]
Source: "{#StagingDir}\hot-sfxd.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StagingDir}\data\*"; DestDir: "{app}\data"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#StagingDir}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
