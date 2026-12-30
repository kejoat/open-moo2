OpenMOO2 - open-source remake of Master of Orion II: Battle at Antares
======================================================================

[Deutsch weiter unten]

OpenMOO2 contains nothing of the original game. You need your own copy of it (an installed game, a disc image or
the disc). Your copy is only read.

Start
  Windows: the start menu entry "OpenMOO2", or openmoo2.exe. "OpenMOO2 Classic" (or openmoo2.exe --classic) shows
           the original's 640x480 picture.
  Linux:   make the AppImage executable and run it; --classic as above.

The first start opens the import screen: it finds an installed copy by itself or asks for the folder or the disc
image, checks it, imports it once and starts the game.

Where your files are
  Settings: openmoo2.ini next to the program, with an explanation of every setting. If that folder cannot be written
           to (an installation for all users, the AppImage): in the user's folder below. The logs lie beside it in
           the folder "logs"; for a bug report see docs/logging.md on the project page.
  Windows: %APPDATA%\OpenMOO2 (data, saves)
  Linux:   ~/.local/share/OpenMOO2 (data, saves) and ~/.config/OpenMOO2 (openmoo2.ini, logs)
  Beside the folder "saves" you can make these ones for files of your own (only in the Remake):
           mods, campaigns, pictures (with pictures/pointers for mouse pointers) and own-sounds.
  Portable mode (a file portable.txt next to the program, on Linux next to the AppImage): the folder "userdata"
           beside it. In earlier versions the file did nothing beside an AppImage. If yours has been there already,
           copy the contents of the two Linux folders above into "userdata" to keep your saves and settings.
Updating or removing the program keeps these files and folders; delete them by hand if you do not want them any more.

System
  Windows 10 (version 1903 or later) or Windows 11, 64 bit. The Visual C++ runtime comes with the program.
  Linux: 64 bit x86, a desktop with X11 or Wayland, and the system's libraries glibc 2.38 or later and libstdc++ of
           GCC 13.2 or later: Ubuntu 24.04, Debian 13, Fedora 39 and newer ones. On an older system (Ubuntu 22.04,
           Debian 12) nothing opens; started in a terminal the program says that a GLIBC version was not found.
           On GNOME the title bar of the window comes from the system's library libdecor (Debian, Ubuntu:
           libdecor-0-0 and libdecor-0-plugin-1-gtk). Without it use the full screen (F11), or start with
           SDL_VIDEO_DRIVER=x11.

Licence and source code
  AGPL-3.0-only (file LICENSE; commercial licences: COMMERCIAL.md). Libraries: THIRD_PARTY_NOTICES.md and the folder
  "licenses". Source code of this version and the documentation: https://github.com/kejoat/open-moo2
  OpenAL Soft (OpenAL32.dll, libopenal.so.1) is under the LGPL 2.1: you may put your own file in its place. Its source,
  with our changes, lies as OpenMOO2-<version>-openal-soft-source.zip where you got this package. Its head data for
  headphones: KEMAR measurements by Bill Gardner and Keith Martin, Copyright 1994 MIT Media Laboratory.

Deutsch
-------

OpenMOO2 enthält nichts vom Originalspiel. Es braucht die eigene Kopie (installiertes Spiel, Disc-Abbild oder
Disc). Die Kopie wird nur gelesen.

Start
  Windows: Startmenü-Eintrag "OpenMOO2" oder openmoo2.exe. "OpenMOO2 Classic" (oder openmoo2.exe --classic) zeigt
           das originale 640x480-Bild.
  Linux:   das AppImage ausführbar machen und starten; --classic wie oben.

Beim ersten Start öffnet sich der Import: Er findet eine installierte Kopie selbst oder fragt nach dem Ordner oder
dem Disc-Abbild, prüft sie, importiert sie einmal und startet das Spiel.

Wo die eigenen Dateien liegen
  Einstellungen: openmoo2.ini neben dem Programm, mit einer (englischen) Erklärung zu jeder Einstellung. Kann dort
           nicht geschrieben werden (Installation für alle Benutzer, AppImage): im Benutzerordner, siehe unten. Die
           Protokolle liegen daneben im Ordner "logs"; für Fehlerberichte siehe docs/logging.md auf der Projektseite.
  Windows: %APPDATA%\OpenMOO2 (data, saves)
  Linux:   ~/.local/share/OpenMOO2 (data, saves) und ~/.config/OpenMOO2 (openmoo2.ini, logs)
  Neben dem Ordner "saves" kannst du diese Ordner für eigene Dateien anlegen (nur im Remake):
           mods, campaigns, pictures (darin pointers für Mauszeiger) und own-sounds.
  Portabler Modus (eine Datei portable.txt neben dem Programm, unter Linux neben dem AppImage): der Ordner
           "userdata" daneben. In früheren Versionen bewirkte die Datei neben einem AppImage nichts. Lag sie bei dir
           schon dort, kopiere den Inhalt der beiden Linux-Ordner von oben nach "userdata"; dann bleiben deine
           Spielstände und Einstellungen.
Beim Aktualisieren oder Entfernen des Programms bleiben diese Dateien und Ordner erhalten; wer sie nicht mehr braucht, löscht sie selbst.

System
  Windows 10 (ab Version 1903) oder Windows 11, 64 Bit. Die Visual-C++-Laufzeit liegt bei.
  Linux: 64-Bit-x86, ein Desktop mit X11 oder Wayland und die Systembibliotheken glibc ab 2.38 und libstdc++ ab
           GCC 13.2: Ubuntu 24.04, Debian 13, Fedora 39 und neuere. Auf einem älteren System (Ubuntu 22.04,
           Debian 12) öffnet sich nichts; im Terminal gestartet meldet das Programm, dass eine GLIBC-Version fehlt.
           Unter GNOME kommt die Titelleiste des Fensters aus der Bibliothek libdecor des Systems (Debian, Ubuntu:
           libdecor-0-0 und libdecor-0-plugin-1-gtk). Fehlt sie, hilft das Vollbild (F11) oder ein Start mit
           SDL_VIDEO_DRIVER=x11.

Lizenz und Quelltext
  AGPL-3.0-only (Datei LICENSE; kommerzielle Lizenzen: COMMERCIAL.md). Bibliotheken: THIRD_PARTY_NOTICES.md und der
  Ordner "licenses". Quelltext dieser Version und Dokumentation: https://github.com/kejoat/open-moo2
  OpenAL Soft (OpenAL32.dll, libopenal.so.1) steht unter der LGPL 2.1: Du darfst deine eigene Datei an ihre Stelle
  setzen. Ihr Quelltext mit unseren Änderungen liegt als OpenMOO2-<version>-openal-soft-source.zip dort, wo du dieses
  Paket bekommen hast. Ihre Kopfdaten für Kopfhörer: KEMAR-Messungen von Bill Gardner und Keith Martin, Copyright 1994
  MIT Media Laboratory.
