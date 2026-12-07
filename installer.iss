[Setup]
AppId=OsuTranslator
AppName=osu! Translator
AppVersion=0.6.2
AppPublisher=filorihold-collab
AppPublisherURL=https://github.com/filorihold-collab/osu-translator
DefaultDirName={localappdata}\Programs\osu! Translator
DefaultGroupName=osu! Translator
OutputDir=installer-output
OutputBaseFilename=osu-Translator-Setup
SetupIconFile=heart.ico
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.22000
UninstallDisplayIcon={app}\osu! Translator.exe

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"

[Files]
Source: "dist\*"; DestDir: "{app}"; Excludes: "ai\*"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "setup-ai.ps1"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\osu! Translator"; Filename: "{app}\osu! Translator.exe"
Name: "{autodesktop}\osu! Translator"; Filename: "{app}\osu! Translator.exe"; Tasks: desktopicon
[Run]
Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\setup-ai.ps1"""; StatusMsg: "Downloading AI model and engine..."; Flags: waituntilterminated

Filename: "{app}\osu! Translator.exe"; Description: "Launch osu! Translator"; Flags: nowait postinstall skipifsilent