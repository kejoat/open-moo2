; OpenMOO2 Windows setup (Inno Setup 7, ADR 0010, issue #292). Built by packaging/windows/build-installer.ps1 from the
; release layout of `cmake --install` (cmake/OpenMOO2Install.cmake). It installs the programs, the rule tables, the
; licence and the third-party notices, never any game data: the program's import screen asks for the player's own copy
; on its first start (docs/installation.md).
;
; Per user, no administrator rights; the task "portable" puts portable.txt next to the program (saves, settings and the
; imported game then live in the folder `userdata` beside it; no uninstaller, no start menu entries).
; Unattended: OpenMOO2-<version>-setup-x64.exe /VERYSILENT /SUPPRESSMSGBOXES [/CURRENTUSER] [/DIR="..."]
;             [/TASKS="portable,desktopicon"] [/LOG="setup.log"]

#ifndef AppVersion
  #error Define AppVersion (/DAppVersion=x.y.z); build-installer.ps1 takes it from openmoo2.exe --version
#endif
#ifndef StageDir
  #error Define StageDir (/DStageDir=<cmake --install prefix>)
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif
#ifndef IconFile
  #error Define IconFile (/DIconFile=<openmoo2.ico>)
#endif

[Setup]
AppId={{88A00772-EF76-4824-A743-0E4F62CB9E9C}
AppName=OpenMOO2
AppVersion={#AppVersion}
AppVerName=OpenMOO2 {#AppVersion}
AppPublisher=open-moo2 project
AppPublisherURL=https://github.com/kejoat/open-moo2
AppSupportURL=https://github.com/kejoat/open-moo2
AppComments=Open-source remake of Master of Orion II. Needs your own copy of the original game.
VersionInfoVersion={#AppVersion}
DefaultDirName={autopf}\OpenMOO2
DefaultGroupName=OpenMOO2
DisableProgramGroupPage=yes
DisableWelcomePage=no
LicenseFile={#StageDir}\share\doc\OpenMOO2\LICENSE
OutputDir={#OutputDir}
OutputBaseFilename=OpenMOO2-{#AppVersion}-setup-x64
SetupIconFile={#IconFile}
UninstallDisplayIcon={app}\openmoo2.ico
UninstallDisplayName=OpenMOO2 {#AppVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
; The language follows Windows; the dialog only appears when neither English nor German matches.
ShowLanguageDialog=auto
SetupLogging=yes
SetupArchitecture=x64
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
; Per user by default (no administrator rights); the dialog offers "all users".
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog commandline
; A portable folder is self-contained: no uninstaller entry.
Uninstallable=not WizardIsTaskSelected('portable')
CreateUninstallRegKey=not WizardIsTaskSelected('portable')

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"

[CustomMessages]
en.PortableTask=Portable mode: keep saves, settings and the imported game in the program folder (for a USB stick; choose a folder you can write to)
de.PortableTask=Portabler Modus: Spielstände, Einstellungen und das importierte Spiel im Programmordner (für einen USB-Stick; einen beschreibbaren Ordner wählen)
en.DesktopTask=Create desktop shortcuts (OpenMOO2 and OpenMOO2 Classic)
de.DesktopTask=Verknüpfungen auf dem Desktop anlegen (OpenMOO2 und OpenMOO2 Classic)
en.LaunchGame=Start OpenMOO2 (on the first start it asks for your own copy of the original game)
de.LaunchGame=OpenMOO2 starten (beim ersten Start fragt es nach der eigenen Kopie des Originalspiels)
en.PortableNotWritable=Portable mode needs a folder you can write to without administrator rights, e.g. on a USB stick or in your user folder. Please go back and choose another folder.
de.PortableNotWritable=Der portable Modus braucht einen Ordner, in den ohne Administratorrechte geschrieben werden kann, z. B. auf einem USB-Stick oder im Benutzerordner. Bitte zurückgehen und einen anderen Ordner wählen.
en.WelcomeText=OpenMOO2 is a free, open-source remake of the space strategy game Master of Orion II: Battle at Antares (1996). It runs in a window or full screen on today's Windows, in the original 640x480 picture (Classic) or with modern comforts (Remake).%n%nOpenMOO2 contains nothing of the original game. It plays with your own copy: when you start it the first time, it finds an installed copy by itself or asks for the folder or the disc image, checks it and imports it. Your copy is only read.
de.WelcomeText=OpenMOO2 ist eine freie Open-Source-Neuumsetzung des Weltraum-Strategiespiels Master of Orion II: Battle at Antares (1996). Es läuft im Fenster oder als Vollbild auf aktuellem Windows, im originalen 640x480-Bild (Classic) oder mit modernen Annehmlichkeiten (Remake).%n%nOpenMOO2 enthält nichts vom Originalspiel. Es spielt mit der eigenen Kopie: Beim ersten Start findet es eine installierte Kopie selbst oder fragt nach dem Ordner oder dem Disc-Abbild, prüft sie und importiert sie. Die Kopie wird nur gelesen.

[Tasks]
Name: "desktopicon"; Description: "{cm:DesktopTask}"; Flags: unchecked
Name: "portable"; Description: "{cm:PortableTask}"; Flags: unchecked

[Files]
; The player's own files beside the program (settings, logs) are never part of the setup: an update must not touch them.
Source: "{#StageDir}\bin\*"; DestDir: "{app}"; Excludes: "openmoo2.ini,settings.ini,logs,userdata"; Flags: ignoreversion recursesubdirs
Source: "{#StageDir}\data\*"; DestDir: "{app}\data"; Flags: ignoreversion recursesubdirs
Source: "{#StageDir}\share\doc\OpenMOO2\*"; DestDir: "{app}\docs"; Flags: ignoreversion recursesubdirs
Source: "{#IconFile}"; DestDir: "{app}"; DestName: "openmoo2.ico"; Flags: ignoreversion
Source: "portable.txt"; DestDir: "{app}"; Tasks: portable; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\OpenMOO2"; Filename: "{app}\openmoo2.exe"; IconFilename: "{app}\openmoo2.ico"; Check: not WizardIsTaskSelected('portable')
; Classic (the original's 640x480 picture) is chosen per launch: its own shortcut, no setting
Name: "{autoprograms}\OpenMOO2 Classic"; Filename: "{app}\openmoo2.exe"; Parameters: "--classic"; IconFilename: "{app}\openmoo2.ico"; Check: not WizardIsTaskSelected('portable')
Name: "{autodesktop}\OpenMOO2"; Filename: "{app}\openmoo2.exe"; IconFilename: "{app}\openmoo2.ico"; Tasks: desktopicon
Name: "{autodesktop}\OpenMOO2 Classic"; Filename: "{app}\openmoo2.exe"; Parameters: "--classic"; IconFilename: "{app}\openmoo2.ico"; Tasks: desktopicon

[Run]
Filename: "{app}\openmoo2.exe"; Description: "{cm:LaunchGame}"; Flags: nowait postinstall skipifsilent

; Saves and the imported game live in %APPDATA%\OpenMOO2 (or <app>\userdata in portable mode), the settings in
; <app>\openmoo2.ini with <app>\logs beside it (docs/configuration.md; for all users: %APPDATA%\OpenMOO2). The setup did
; not install them, so the uninstaller never removes them: a reinstall or an update keeps them.

[Code]
// Portable mode writes into the program folder: refuse a folder that needs administrator rights.
function NextButtonClick(CurPageID: Integer): Boolean;
var
  Probe: String;
begin
  Result := True;
  if (CurPageID = wpSelectDir) and WizardIsTaskSelected('portable') then
  begin
    Probe := AddBackslash(WizardDirValue) + 'openmoo2-write-test.tmp';
    ForceDirectories(WizardDirValue);
    if not SaveStringToFile(Probe, 'x', False) then
    begin
      MsgBox(CustomMessage('PortableNotWritable'), mbError, MB_OK);
      Result := False;
    end
    else
      DeleteFile(Probe);
  end;
end;
