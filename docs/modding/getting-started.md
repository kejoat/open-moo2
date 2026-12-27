# Your first mod in ten minutes

[Deutsch](getting-started.de.md)

You need a text editor and `openmoo2-tool`, which lies beside the game (folder `bin`).

**1. A folder with three files.** Call it `often-council` and put this into it:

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

**2. Check it.**

```
openmoo2-tool mod check often-council
```

It says what the mod changes, or every mistake with file and line. Which numbers there are:

```
openmoo2-tool mod rules council
```

**3. Try it.** Start the game with it, without installing anything:

```
openmoo2 --mod often-council
```

Begin a new game. The Rules window names the mod.

**4. Make one file of it.**

```
openmoo2-tool mod pack often-council often-council.ommod
```

Any zip program does it as well: pack the **content** of the folder (`mod.json` must lie at the top, not in a folder), then change the ending to
`.ommod`. Whoever gets the file puts it into the folder `mods` and switches it on in the window Mods of the main menu.

**5. A new version:** raise `version` and pack again. Games that are running keep the numbers they were begun with.

Next: [`package.md`](package.md), [`rules.md`](rules.md).
