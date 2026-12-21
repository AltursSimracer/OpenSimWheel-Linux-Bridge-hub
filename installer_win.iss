[Setup]
AppId={{8E4A2C1D-7F3B-4B9E-9A12-5D6E8F0C3B21}
AppName=OpenSimWheel HUB 2
AppVersion=2.0.1
AppPublisher=OpenSimWheel
DefaultDirName={autopf}\OpenSimWheel HUB 2
DefaultGroupName=OpenSimWheel HUB 2
AllowNoIcons=yes
OutputDir=dist_win
OutputBaseFilename=OpenSimWheel_HUB_2_Setup_v2.0.1
SetupIconFile=resources\win\opensimwheel-hub.ico
UninstallDisplayIcon={app}\opensimwheel_hub.exe
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible

[Languages]
Name: "italian"; MessagesFile: "compiler:Languages\Italian.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Dirs]
Name: "{app}"; Permissions: users-modify
Name: "{app}\wheel_profiles"; Permissions: users-modify
Name: "{app}\dashboards"; Permissions: users-modify
Name: "{app}\overlays"; Permissions: users-modify

[Files]
Source: "build-msvc\Release\*.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "build-msvc\Release\glfw3.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "build-msvc\Release\satellites\*.exe"; DestDir: "{app}\satellites"; Flags: ignoreversion
Source: "build-msvc\Release\config.ini"; DestDir: "{app}"; Flags: onlyifdoesntexist uninsneveruninstall
Source: "build-msvc\Release\osw_bridge.ini"; DestDir: "{app}"; Flags: onlyifdoesntexist uninsneveruninstall
Source: "build-msvc\Release\lang\*"; DestDir: "{app}\lang"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "build-msvc\Release\web\*"; DestDir: "{app}\web"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "build-msvc\Release\wheel_profiles\*"; DestDir: "{app}\wheel_profiles"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "build-msvc\Release\dashboards\*"; DestDir: "{app}\dashboards"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "build-msvc\Release\overlays\*"; DestDir: "{app}\overlays"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "build-msvc\Release\resources\*"; DestDir: "{app}\resources"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\OpenSimWheel HUB 2"; Filename: "{app}\opensimwheel_hub.exe"; WorkingDir: "{app}"
Name: "{group}\Wheel & Pedal Tuner"; Filename: "{app}\osw_wheel_tuner.exe"; WorkingDir: "{app}"
Name: "{group}\Dash Studio"; Filename: "{app}\osw_dash_studio.exe"; WorkingDir: "{app}"
Name: "{group}\Overlay HUD"; Filename: "{app}\osw_overlay_hud.exe"; WorkingDir: "{app}"
Name: "{group}\Timing Tower"; Filename: "{app}\osw_timing_tower.exe"; WorkingDir: "{app}"
Name: "{group}\LED Studio"; Filename: "{app}\osw_led_studio.exe"; WorkingDir: "{app}"
Name: "{group}\Disinstalla OpenSimWheel HUB 2"; Filename: "{uninstallexe}"
Name: "{autodesktop}\OpenSimWheel HUB 2"; Filename: "{app}\opensimwheel_hub.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\opensimwheel_hub.exe"; Description: "Avvia OpenSimWheel HUB 2"; Flags: nowait postinstall skipifsilent