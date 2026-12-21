#ifndef NyxVersion
  #define NyxVersion "1.0.0"
#endif

[Setup]
AppId={{8D6E4A22-91B5-4C1D-B3E9-6F7A21C84010}
AppName=Nyx
AppVersion={#NyxVersion}
AppPublisher=Nyx Project
AppPublisherURL=https://github.com/indoctrinatedrecluse/Nyx
DefaultDirName={autopf}\Nyx
DefaultGroupName=Nyx
DisableDirPage=no
DisableProgramGroupPage=yes
LicenseFile=..\LICENSE
OutputDir=..\dist
OutputBaseFilename=Nyx-v{#NyxVersion}-win64-setup
SetupIconFile=..\assets\icon\nyx.ico
UninstallDisplayIcon={app}\nyx-host.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
PrivilegesRequiredOverridesAllowed=dialog
ChangesAssociations=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a &Desktop shortcut"; GroupDescription: "Shortcuts:"
Name: "startmenu"; Description: "Create a &Start Menu shortcut"; GroupDescription: "Shortcuts:"
Name: "contextmenu"; Description: "Add ""Play with Nyx"" to Explorer right-click menu for audio files"; GroupDescription: "File integration:"

[Files]
Source: "..\dist\Nyx\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Nyx"; Filename: "{app}\nyx-host.exe"; Tasks: startmenu
Name: "{group}\Nyx Theme Picker"; Filename: "{app}\nyx-host.exe"; Parameters: "--picker"; Tasks: startmenu
Name: "{group}\Nyx Mini Widget"; Filename: "{app}\nyx-host.exe"; Parameters: "--widget"; Tasks: startmenu
Name: "{group}\Uninstall Nyx"; Filename: "{uninstallexe}"; Tasks: startmenu
Name: "{autodesktop}\Nyx"; Filename: "{app}\nyx-host.exe"; Tasks: desktopicon

[Registry]
; Explorer right-click "Play with Nyx" for supported audio formats (HKCU-safe via HKA)
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.wav\shell\PlayWithNyx"; ValueType: string; ValueName: ""; ValueData: "Play with Nyx"; Tasks: contextmenu; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.wav\shell\PlayWithNyx"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\nyx-host.exe"",0"; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.wav\shell\PlayWithNyx\command"; ValueType: string; ValueName: ""; ValueData: """{app}\nyx-host.exe"" ""%1"""; Tasks: contextmenu

Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.flac\shell\PlayWithNyx"; ValueType: string; ValueName: ""; ValueData: "Play with Nyx"; Tasks: contextmenu; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.flac\shell\PlayWithNyx"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\nyx-host.exe"",0"; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.flac\shell\PlayWithNyx\command"; ValueType: string; ValueName: ""; ValueData: """{app}\nyx-host.exe"" ""%1"""; Tasks: contextmenu

Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.mp3\shell\PlayWithNyx"; ValueType: string; ValueName: ""; ValueData: "Play with Nyx"; Tasks: contextmenu; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.mp3\shell\PlayWithNyx"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\nyx-host.exe"",0"; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.mp3\shell\PlayWithNyx\command"; ValueType: string; ValueName: ""; ValueData: """{app}\nyx-host.exe"" ""%1"""; Tasks: contextmenu

Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.ogg\shell\PlayWithNyx"; ValueType: string; ValueName: ""; ValueData: "Play with Nyx"; Tasks: contextmenu; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.ogg\shell\PlayWithNyx"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\nyx-host.exe"",0"; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.ogg\shell\PlayWithNyx\command"; ValueType: string; ValueName: ""; ValueData: """{app}\nyx-host.exe"" ""%1"""; Tasks: contextmenu

Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.oga\shell\PlayWithNyx"; ValueType: string; ValueName: ""; ValueData: "Play with Nyx"; Tasks: contextmenu; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.oga\shell\PlayWithNyx"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\nyx-host.exe"",0"; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.oga\shell\PlayWithNyx\command"; ValueType: string; ValueName: ""; ValueData: """{app}\nyx-host.exe"" ""%1"""; Tasks: contextmenu

Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.opus\shell\PlayWithNyx"; ValueType: string; ValueName: ""; ValueData: "Play with Nyx"; Tasks: contextmenu; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.opus\shell\PlayWithNyx"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\nyx-host.exe"",0"; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.opus\shell\PlayWithNyx\command"; ValueType: string; ValueName: ""; ValueData: """{app}\nyx-host.exe"" ""%1"""; Tasks: contextmenu

Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.m4a\shell\PlayWithNyx"; ValueType: string; ValueName: ""; ValueData: "Play with Nyx"; Tasks: contextmenu; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.m4a\shell\PlayWithNyx"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\nyx-host.exe"",0"; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.m4a\shell\PlayWithNyx\command"; ValueType: string; ValueName: ""; ValueData: """{app}\nyx-host.exe"" ""%1"""; Tasks: contextmenu

Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.mp4\shell\PlayWithNyx"; ValueType: string; ValueName: ""; ValueData: "Play with Nyx"; Tasks: contextmenu; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.mp4\shell\PlayWithNyx"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\nyx-host.exe"",0"; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.mp4\shell\PlayWithNyx\command"; ValueType: string; ValueName: ""; ValueData: """{app}\nyx-host.exe"" ""%1"""; Tasks: contextmenu

Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.aac\shell\PlayWithNyx"; ValueType: string; ValueName: ""; ValueData: "Play with Nyx"; Tasks: contextmenu; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.aac\shell\PlayWithNyx"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\nyx-host.exe"",0"; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.aac\shell\PlayWithNyx\command"; ValueType: string; ValueName: ""; ValueData: """{app}\nyx-host.exe"" ""%1"""; Tasks: contextmenu

Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.m4b\shell\PlayWithNyx"; ValueType: string; ValueName: ""; ValueData: "Play with Nyx"; Tasks: contextmenu; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.m4b\shell\PlayWithNyx"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\nyx-host.exe"",0"; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\SystemFileAssociations\.m4b\shell\PlayWithNyx\command"; ValueType: string; ValueName: ""; ValueData: """{app}\nyx-host.exe"" ""%1"""; Tasks: contextmenu

; .nyx theme pack association (open directly in Nyx)
Root: HKA; Subkey: "Software\Classes\.nyx"; ValueType: string; ValueName: ""; ValueData: "NyxThemePack"; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\NyxThemePack"; ValueType: string; ValueName: ""; ValueData: "Nyx Theme Pack"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\NyxThemePack\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\nyx-host.exe,0"
Root: HKA; Subkey: "Software\Classes\NyxThemePack\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\nyx-host.exe"" --theme ""%1"""

[Run]
Filename: "{app}\nyx-host.exe"; Description: "Launch Nyx now"; Flags: nowait postinstall skipifsilent
