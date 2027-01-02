# Your first mod in ten minutes

[Deutsch](getting-started.de.md)

You need OpenMOO2, started once with your copy of the game, and a text editor. The one that comes with the system is enough.

**On Windows, first let the endings of files be shown:** in the window of any folder "View", "Show", "File name extensions". Without that a file called `mod.json` may
really be `mod.json.txt`, and nobody sees why it does not work. In Notepad choose "All files" as the type when you save, and "UTF-8" as the encoding.

**1. A folder with three files.** Make a folder `often-council` wherever you like, for example in your documents, with two folders `text` and `rules` in it:

```
often-council
├── mod.json
├── text
│   └── en.json
└── rules
    └── council.json
```

`mod.json`: who made it and what it is called. The `id` is your name, a dot and a name for the mod; never change it again.

```json
{
  "format": "openmoo2-mod",
  "format_version": "1.0",
  "package": {
    "id": "your-name.often-council",
    "version": "1.0.0",
    "title": "title",
    "summary": "summary",
    "authors": [{ "name": "Your Name" }],
    "licence": "CC0-1.0",
    "languages": ["en"],
    "default_language": "en"
  }
}
```

`licence` says what others may do with your mod. It is your choice: `CC0-1.0` lets everybody do everything, any other licence is just as good.

`text/en.json`: the words. `title` above is the name of a text here.

```json
{ "title": "The council meets often", "summary": "The council meets every 10 turns." }
```

`rules/council.json`: the numbers.

```json
{ "set": { "council.interval": 10 } }
```

**2. Open a terminal and tell it where the program is.** Open it in the folder that **holds** `often-council`, not inside of it.

*Windows:* right-click on an empty place in the window of that folder, "Open in Terminal" (Windows 10: with Shift held, "Open PowerShell window here"). Then these two lines. If you chose another
folder in the setup, or a portable copy, write that folder instead; installed for all users it is `C:\Program Files\OpenMOO2`.

```powershell
Set-Alias openmoo2 "$HOME\AppData\Local\Programs\OpenMOO2\openmoo2.exe"
Set-Alias openmoo2-tool "$HOME\AppData\Local\Programs\OpenMOO2\openmoo2-tool.exe"
```

*Linux:* the AppImage holds both programs. Write the place and the name of yours:

```sh
alias openmoo2="'$HOME/Downloads/OpenMOO2-1.0.0-x86_64.AppImage'"
alias openmoo2-tool="'$HOME/Downloads/OpenMOO2-1.0.0-x86_64.AppImage' --tool"
```

The terminal knows this until you close it.

**3. Check it.**

```
openmoo2-tool mod check often-council
```

It says what the mod changes, here `council.interval: 10 instead of` the number of the game. Or it names every mistake with file and line; the most common ones are
explained in [`package.md`](package.md#messages). A line `is left out` means that a file has a wrong name or lies in a wrong folder. Which numbers there are:

```
openmoo2-tool mod rules council
```

**4. Try it.** Start the Remake with your mod, without installing the mod:

```
openmoo2 --modern --mod often-council
```

`--modern` is there in case your settings say Classic, which refuses mods.

Begin a new game. The window with the rules names the mod at the left. (In the window Mods the switches are fixed in such a run.)

**5. Make one file of it.**

```
openmoo2-tool mod pack often-council often-council.ommod
```

A zip program can do it too: pack the **content** of the folder (`mod.json` must lie at the top, not in a folder), only the files of the mod (no
`desktop.ini`, `Thumbs.db` or files of your editor), change the ending from `.zip` to `.ommod` and check that file with `mod check`. `mod pack` is the surer way.

Whoever gets the file puts it into the folder `mods` and switches it on in the window Mods of the main menu. That is `%APPDATA%\OpenMOO2\mods` on
Windows, `~/.local/share/OpenMOO2/mods` on Linux and `userdata\mods` beside a portable copy; the window makes the folder when it is opened for the first
time. A folder of your own for your saves does not move it. You can put your folder `often-council` there, too, while you work on it.

**6. A new version:** raise `version` and pack again, with `--force`, which replaces the old file. Games that are running keep the numbers they were begun with.

```
openmoo2-tool mod pack often-council often-council.ommod --force
```

**A second mod:** copy the folder, and give the copy an `id` of its own.

Next: [`package.md`](package.md), [`rules.md`](rules.md).

## How long the words may be

The title of a mod is one line of at most 60 characters and must not be empty, its summary has at most 1000 characters. Signs that the letters of the game do not have are a warning of `mod check`.
For `@`, `^` and `~` the game draws a stroke. A text of a script that is too long for its place is cut in its middle; `mod check` says both ([`package.md`](package.md)).
