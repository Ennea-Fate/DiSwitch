#ifndef PayloadDir
  #error Specify /DPayloadDir=<folder containing the compiled DiSwitch>
#endif

#define AppVersion GetStringFileInfo(PayloadDir + "\DiSwitch.exe", "ProductVersion")

[Setup]
AppId={{9D7CFAD8-8985-4A53-8DAA-5A9158491B6C}
AppName=DiSwitch
AppVersion={#AppVersion}
DefaultDirName={localappdata}\Programs\DiSwitch
DisableDirPage=no
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir=..\dist\installer
OutputBaseFilename=DiSwitch-{#AppVersion}-Setup-x64
SetupIconFile=..\DiSwitch.ico
InfoBeforeFile=..\..\THIRD_PARTY.md
UninstallDisplayIcon={app}\DiSwitch.exe
AppMutex=Local\DiSwitch.Tray
WizardStyle=modern

[Languages]
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked
Name: "autostart"; Description: "{cm:StartWithWindows}"; Flags: unchecked

[CustomMessages]
russian.StartWithWindows=Запускать DiSwitch при входе в Windows
english.StartWithWindows=Start DiSwitch when I sign in to Windows

[Files]
Source: "..\..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\THIRD_PARTY.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\LICENSES\*"; DestDir: "{app}\Licenses"; Flags: ignoreversion
Source: "{#PayloadDir}\DiSwitch.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PayloadDir}\DiSwitchMonitor.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PayloadDir}\Qt6Core.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PayloadDir}\Qt6Gui.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PayloadDir}\Qt6Widgets.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PayloadDir}\libgcc_s_seh-1.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PayloadDir}\libstdc++-6.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PayloadDir}\libwinpthread-1.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PayloadDir}\platforms\qwindows.dll"; DestDir: "{app}\platforms"; Flags: ignoreversion
Source: "{#PayloadDir}\Licenses\*"; DestDir: "{app}\Licenses"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{userprograms}\DiSwitch"; Filename: "{app}\DiSwitch.exe"; WorkingDir: "{app}"
Name: "{userdesktop}\DiSwitch"; Filename: "{app}\DiSwitch.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "DiSwitch"; ValueData: """{app}\DiSwitch.exe"""; Flags: uninsdeletevalue; Tasks: autostart

[Run]
Filename: "{app}\DiSwitch.exe"; WorkingDir: "{app}"; Description: "{cm:LaunchProgram,DiSwitch}"; Flags: postinstall nowait skipifsilent unchecked
