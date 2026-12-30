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
; Always ask for the folder: "auto" hides the page when OpenMOO2 is installed, and a portable copy needs a folder of its own.
DisableDirPage=no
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
; Windows 10 version 1903: the UTF-8 manifest of the programs counts from there on (packaging/README.txt names it too)
MinVersion=10.0.18362
; Per user by default (no administrator rights); the dialog offers "all users".
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog commandline
; A portable folder is self-contained: no uninstaller entry.
Uninstallable=not WizardIsTaskSelected('portable')
CreateUninstallRegKey=not WizardIsTaskSelected('portable')

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"

; Inno Setup's own texts with ours in their place (#2607, #2608)
[Messages]
en.WelcomeLabel2=This will install [name/ver] on your computer.%n%nOpenMOO2 is a free, open-source remake of the space strategy game Master of Orion II: Battle at Antares (1996).%n%nIt contains nothing of the original game: you need your own copy. When you start OpenMOO2 the first time, it finds an installed copy by itself or asks for the folder or the disc image, and imports it. Your copy is only read.
de.WelcomeLabel2=[name/ver] wird jetzt auf diesem Computer installiert.%n%nOpenMOO2 ist eine freie Open-Source-Neuumsetzung des Weltraum-Strategiespiels Master of Orion II: Battle at Antares (1996).%n%nEs enthält nichts vom Originalspiel: Du brauchst deine eigene Kopie. Beim ersten Start findet OpenMOO2 eine installierte Kopie selbst oder fragt nach dem Ordner oder dem Disc-Abbild und importiert sie. Deine Kopie wird nur gelesen.
en.ConfirmUninstall=Do you want to remove %1?%n%nOnly the program is removed. Your saves, your settings and the imported game stay on this computer; at the end you read in which folders.
de.ConfirmUninstall=Möchtest du %1 entfernen?%n%nEntfernt wird nur das Programm. Deine Spielstände, deine Einstellungen und das importierte Spiel bleiben auf diesem Computer; am Ende steht, in welchen Ordnern.
en.UninstalledAll=%1 was removed from this computer.
de.UninstalledAll=%1 wurde von diesem Computer entfernt.

[CustomMessages]
en.KeptFiles=These files of yours stay on this computer:%n%n%1%n%nA new installation finds them again. If you do not want them any more, delete them by hand.
de.KeptFiles=Diese Dateien von dir bleiben auf diesem Computer:%n%n%1%n%nEine neue Installation findet sie wieder. Wenn du sie nicht mehr brauchst, lösche sie selbst.
en.KeptUserFolder=the imported game, saves, mods, own files, and settings where they are kept there
de.KeptUserFolder=das importierte Spiel, Spielstände, Mods, eigene Dateien, und Einstellungen, wo sie dort liegen
en.KeptEveryUser=everybody who has played on this computer has such a folder of their own
de.KeptEveryUser=jeder, der auf diesem Computer gespielt hat, hat so einen eigenen Ordner
en.KeptBeside=settings and logs
de.KeptBeside=Einstellungen und Protokolle
en.PortableTask=Portable mode: keep saves, settings and the imported game in the program folder (for a USB stick; choose a folder you can write to)
de.PortableTask=Portabler Modus: Spielstände, Einstellungen und das importierte Spiel im Programmordner (für einen USB-Stick; einen beschreibbaren Ordner wählen)
en.DesktopTask=Create desktop shortcuts (OpenMOO2 and OpenMOO2 Classic)
de.DesktopTask=Verknüpfungen auf dem Desktop anlegen (OpenMOO2 und OpenMOO2 Classic)
en.LaunchGame=Start OpenMOO2 (on the first start it asks for your own copy of the original game)
de.LaunchGame=OpenMOO2 starten (beim ersten Start fragt es nach der eigenen Kopie des Originalspiels)
en.PortableNotWritable=Portable mode needs a folder you can write to without administrator rights, e.g. on a USB stick or in your user folder. Please go back and choose another folder.
de.PortableNotWritable=Der portable Modus braucht einen Ordner, in den ohne Administratorrechte geschrieben werden kann, z. B. auf einem USB-Stick oder im Benutzerordner. Bitte zurückgehen und einen anderen Ordner wählen.
en.PortableOverInstalled=OpenMOO2 is already installed in this folder. In portable mode it would no longer find your saves, your settings and the imported game. Please go back and choose another folder for the portable copy.
de.PortableOverInstalled=In diesem Ordner ist OpenMOO2 bereits installiert. Im portablen Modus würde es die Spielstände, die Einstellungen und das importierte Spiel nicht mehr finden. Bitte zurückgehen und für die portable Kopie einen anderen Ordner wählen.

[Tasks]
Name: "desktopicon"; Description: "{cm:DesktopTask}"; Flags: unchecked
Name: "portable"; Description: "{cm:PortableTask}"; Flags: unchecked

[InstallDelete]
; The program reads every *.rules file of this folder, and a table that stands in two files stops it: an update takes the
; files of the older version away first. The licences belong to the libraries of this version only.
Type: files; Name: "{app}\data\rules\classic-1.31\*.rules"
; A campaign is read whole, too: a text or a script that this version no longer has would still count.
Type: filesandordirs; Name: "{app}\data\campaigns\tutorial"
Type: files; Name: "{app}\docs\licenses\*.txt"

[Files]
; The player's own files beside the program (settings, logs) are never part of the setup: an update must not touch them.
Source: "{#StageDir}\bin\*"; DestDir: "{app}"; Excludes: "openmoo2.ini,settings.ini,logs,userdata"; Flags: ignoreversion recursesubdirs
Source: "{#StageDir}\data\*"; DestDir: "{app}\data"; Flags: ignoreversion recursesubdirs
Source: "{#StageDir}\share\doc\OpenMOO2\*"; DestDir: "{app}\docs"; Flags: ignoreversion recursesubdirs
; Licences of parts that do not come from vcpkg (Inno Setup itself: the setup and the uninstaller contain it)
Source: "..\licenses\windows\*.txt"; DestDir: "{app}\docs\licenses"; Flags: ignoreversion
Source: "{#IconFile}"; DestDir: "{app}"; DestName: "openmoo2.ico"; Flags: ignoreversion
Source: "portable.txt"; DestDir: "{app}"; Tasks: portable; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\OpenMOO2"; Filename: "{app}\openmoo2.exe"; IconFilename: "{app}\openmoo2.ico"; Check: not WizardIsTaskSelected('portable')
; Classic (the original's 640x480 picture) is chosen per launch: its own shortcut, no setting
Name: "{autoprograms}\OpenMOO2 Classic"; Filename: "{app}\openmoo2.exe"; Parameters: "--classic"; IconFilename: "{app}\openmoo2.ico"; Check: not WizardIsTaskSelected('portable')
Name: "{autodesktop}\OpenMOO2"; Filename: "{app}\openmoo2.exe"; IconFilename: "{app}\openmoo2.ico"; Tasks: desktopicon and not portable
Name: "{autodesktop}\OpenMOO2 Classic"; Filename: "{app}\openmoo2.exe"; Parameters: "--classic"; IconFilename: "{app}\openmoo2.ico"; Tasks: desktopicon and not portable
; A portable copy has icons of its own: those of an installed copy stay with it (#2529)
Name: "{autodesktop}\OpenMOO2 (portable)"; Filename: "{app}\openmoo2.exe"; IconFilename: "{app}\openmoo2.ico"; Tasks: desktopicon and portable
Name: "{autodesktop}\OpenMOO2 Classic (portable)"; Filename: "{app}\openmoo2.exe"; Parameters: "--classic"; IconFilename: "{app}\openmoo2.ico"; Tasks: desktopicon and portable

[Run]
Filename: "{app}\openmoo2.exe"; Description: "{cm:LaunchGame}"; Flags: nowait postinstall skipifsilent

; Saves and the imported game live in %APPDATA%\OpenMOO2 (or <app>\userdata in portable mode), the settings in
; <app>\openmoo2.ini with <app>\logs beside it (docs/configuration.md; for all users: %APPDATA%\OpenMOO2). The setup did
; not install them, so the uninstaller never removes them: a reinstall or an update keeps them.

[Code]
// True when the folder is the given one or lies below it.
function IsBelow(Dir, Parent: String): Boolean;
begin
  Result := Pos(Uppercase(AddBackslash(Parent)), Uppercase(AddBackslash(ExpandFileName(Dir)))) = 1;
end;

// True when a file can be written into the folder. Leaves nothing behind.
function CanWriteIn(Dir: String): Boolean;
var
  Probe: String;
  Existed: Boolean;
begin
  Existed := DirExists(Dir);
  ForceDirectories(Dir);
  Probe := AddBackslash(Dir) + 'openmoo2-write-test.tmp';
  Result := SaveStringToFile(Probe, 'x', False);
  DeleteFile(Probe);
  if not Existed then
    RemoveDir(Dir);
end;

// The folder of a portable copy stays one (#2529): the task is ticked by itself, so an update makes no installed copy of it.
// With an uninstaller there it is an installed copy to which somebody has added portable.txt by hand: that one stays installed.
// Whoever goes back and takes another folder loses only the tick that the setup has made, never one of his own.
var
  TickedBySetup: Boolean;

procedure KeepPortable;
var
  Dir: String;
begin
  Dir := AddBackslash(WizardDirValue);
  if FileExists(Dir + 'portable.txt') and not FileExists(Dir + 'unins000.exe') then
  begin
    if not WizardIsTaskSelected('portable') then
    begin
      WizardSelectTasks('portable');
      TickedBySetup := True;
    end;
  end
  else if TickedBySetup then
  begin
    WizardSelectTasks('!portable');
    TickedBySetup := False;
  end;
end;

// The tick is seen when the page of the tasks opens.
procedure CurPageChanged(CurPageID: Integer);
begin
  if CurPageID = wpSelectTasks then
    KeepPortable;
end;

// Portable mode keeps everything in the program folder. It refuses the folder of an installed copy (its saves and settings
// would seem lost) and one the player cannot write to. The question comes on the tasks page: on the folder page, which
// stands before it, nobody has chosen portable mode yet. An unattended setup ends here with an exit code other than 0.
function NextButtonClick(CurPageID: Integer): Boolean;
var
  Dir, Problem: String;
begin
  Result := True;
  if CurPageID <> wpSelectTasks then
    Exit;
  KeepPortable;  // once more: the tick may have been taken away
  if not WizardIsTaskSelected('portable') then
    Exit;
  Dir := WizardDirValue;
  Problem := '';
  // A setup with administrator rights can write into "Program Files", the player who starts the game later cannot.
  if FileExists(AddBackslash(Dir) + 'openmoo2.exe') and not FileExists(AddBackslash(Dir) + 'portable.txt') then
    Problem := 'PortableOverInstalled'
  else if IsBelow(Dir, ExpandConstant('{commonpf}')) or IsBelow(Dir, ExpandConstant('{commonpf32}')) or not CanWriteIn(Dir) then
    Problem := 'PortableNotWritable';
  if Problem <> '' then
  begin
    SuppressibleMsgBox(CustomMessage(Problem), mbError, MB_OK, IDOK);
    Result := False;
  end;
end;

// One more folder in the list of what stays, with the words for what is in it.
procedure AddKept(var Kept: String; Folder, Words: String);
begin
  if Kept <> '' then
    Kept := Kept + #13#10#13#10;
  Kept := Kept + Folder + #13#10 + '(' + CustomMessage(Words) + ')';
end;

// The uninstaller deletes nothing of the player's, so it says what stays and where (#2607). Only what is really there;
// an unattended removal shows nothing.
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Folder, Kept: String;
begin
  if (CurUninstallStep <> usPostUninstall) or UninstallSilent then
    Exit;
  Kept := '';
  Folder := ExpandConstant('{userappdata}\OpenMOO2');
  if DirExists(Folder) then
    AddKept(Kept, Folder, 'KeptUserFolder');
  Folder := ExpandConstant('{app}');
  // An installed copy to which somebody has added portable.txt keeps everything here (see KeepPortable).
  if DirExists(Folder + '\userdata') then
    AddKept(Kept, Folder + '\userdata', 'KeptUserFolder');
  if FileExists(Folder + '\openmoo2.ini') or DirExists(Folder + '\logs') then
    AddKept(Kept, Folder, 'KeptBeside');
  // The folder above is that of the account that removes the program, which may be another one than the player's.
  if IsAdminInstallMode then
    AddKept(Kept, '%APPDATA%\OpenMOO2', 'KeptEveryUser');
  if Kept <> '' then
    SuppressibleMsgBox(FmtMessage(CustomMessage('KeptFiles'), [Kept]), mbInformation, MB_OK, IDOK);
end;
