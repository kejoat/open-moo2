# Music and sounds

[Deutsch](sounds.de.md)

A WAV, FLAC or OGG file with the right name takes the place of a piece of music or a sound of the game. Only in the Remake; Classic keeps the original's.
FLAC is the same sound in about half the size, OGG (Vorbis) about a tenth of it with a small loss. MP3 and Opus do not work: save the sound as one of the three.

| Where the files lie | For what |
|---|---|
| in a mod: `music/battle-1.wav`, `sounds/click.flac` | to pass on. Every file name stands in the lists below; each may end in `.flac` or `.ogg` instead of `.wav` |
| in the folder `own-sounds` beside the folder of your saves: `own-sounds/music/battle-1.wav`, `own-sounds/sounds/click.wav` (Windows `%APPDATA%\OpenMOO2\own-sounds`, Linux `~/.local/share/OpenMOO2/own-sounds`, a portable copy `userdata/own-sounds`; if you chose a folder for the saves, beside that one) | for yourself, without a mod. Make the folders yourself |

- Your own file wins over every mod; of two mods the lower one in the window Mods wins, unless it
  has to come first: a mod that another one needs, or names in `after`, counts before that one.
- A sound for which there is no file stays that of the game. You need not replace all of them.
- One file for each sound: `click.wav` and `click.flac` together are a mistake in a mod; in your own folders FLAC goes before OGG, and OGG before WAV.
- **When it counts:** at once when you close the window Mods, also in a running game; sounds are never part of a save. A new file in your own
  folders counts from the next start on, or when you open the list below. The switch "Own sounds" (options, page Sound) also silences those of mods.
- **Which files are in use, and why one is not:** options, page Sound, "Own sounds in use...". The list names every piece and sound with the file or mod that replaces it,
  the files that are not used with the reason, and the name a file needs for all others. Opening it also looks for new files.

## What a file must be

| | |
|---|---|
| Kind | WAV (PCM, 8 or 16 bit), FLAC (8 to 24 bit) or OGG Vorbis with one piece in it; one or two channels, 8,000 to 48,000 Hz. 16 bit with 44,100 Hz is a good choice |
| Length | music 1 second to 10 minutes, a sound at most 15 seconds |
| Size in a mod | 32 MiB for a piece of music, 4 MiB for a sound, 64 MiB for the whole mod. 32 MiB of WAV are 3 minutes of stereo with 16 bit and 44,100 Hz, or 6 minutes with 22,050 Hz; as FLAC usually about 6 and 12; as OGG in good quality more than the 10 minutes a piece may last. In your own folders only the length counts |
| Notes and pictures in the file | are passed over. The sound must begin within the first 1 MiB; save a file with a large picture without it |

- **Speed** is that of the file. Some sounds are played a little lower by the game, for example hits on large ships; yours, too.
- **Place:** in a battle a sound comes from where it happens. There both channels of a stereo file become one.
- **Loudness:** the game makes your file as loud as the one it replaces, so nobody is startled; a quiet one becomes at most twice as loud. Loud and
  quiet places inside a file stay as they are. The volumes of the options count as for the game's own sounds.
- **Music loops** from its last sample to its first, without a gap. Let both fit together, and leave no silence at the end. Only `science` plays once.
  The game fades a piece in and out by itself.
- **No sound at all:** a file with a tenth of a second of silence (music: one second).

```
openmoo2-tool mod sounds            all names
openmoo2-tool mod check my-mod      which files count, how long they are, and what is wrong
```

In a mod a file whose beginning is damaged, or one of another kind, is a mistake, and nothing of the mod counts until it is repaired. Damage further
inside is found by `mod check`, which reads the whole file; the game notices it only when it plays the file, then you hear the game's own sound and the
rest of the mod counts. A WAV is the exception: damaged sound inside one that lies in a folder or was packed by `mod pack` is not noticed while it
plays, so you hear the damage, also with a WAV of your own. A file with an unknown name is only left out with a note. In your own folders each file stands for itself: one that cannot be
played is left out, the game says so once, and you hear the game's own sound. That holds too for a file of yours that turns out to be damaged while it is
played: no other file of yours or of a mod takes its place until it is repaired or removed.

Make the file of the mod with `mod pack`: it leaves the sounds as they are. Another zip program packs them, and then a long piece begins a second or two later.

A piece of music that is FLAC or OGG is looked through once before it is first played: is it whole, how long, how loud. So it begins a moment later the first time (less than a second for three minutes);
after that it comes at once until you leave the game.
Save long sounds as WAV: a FLAC or OGG sound of more than about three seconds may be the game's own the first time.

An example with a script that makes its tones: [`examples/mods/own-tones`](../../examples/mods/own-tones/README.md). Put only sounds into a mod that you
may pass on.

## Music

| File | What it is | Was es ist |
|---|---|---|
| `music/map-1.wav` | map, lists and menus, first piece | Karte, Listen und Menüs, erstes Stück |
| `music/map-2.wav` | map, lists and menus, second piece | Karte, Listen und Menüs, zweites Stück |
| `music/map-3.wav` | map, lists and menus, third piece | Karte, Listen und Menüs, drittes Stück |
| `music/battle-1.wav` | a battle in space, first piece | Raumschlacht, erstes Stück |
| `music/battle-2.wav` | a battle in space, second piece | Raumschlacht, zweites Stück |
| `music/battle-3.wav` | a battle in space, third piece | Raumschlacht, drittes Stück |
| `music/ship-design.wav` | the design of a ship | Schiffsentwurf |
| `music/ground-battle.wav` | troops land on a colony | Truppen landen auf einer Kolonie |
| `music/science.wav` | a new technology; plays once | Neue Technologie; spielt einmal |
| `music/news.wav` | the news | Nachrichten |
| `music/council.wav` | the council | Der Rat |
| `music/invaders.wav` | the room of the invaders | Der Raum der Invasoren |
| `music/audience-1.wav` | friendly words of race 1 | Freundliche Worte von Volk 1 |
| `music/audience-2.wav` | friendly words of race 2 | Freundliche Worte von Volk 2 |
| `music/audience-3.wav` | friendly words of race 3 | Freundliche Worte von Volk 3 |
| `music/audience-4.wav` | friendly words of race 4 | Freundliche Worte von Volk 4 |
| `music/audience-5.wav` | friendly words of race 5 | Freundliche Worte von Volk 5 |
| `music/audience-6.wav` | friendly words of race 6 | Freundliche Worte von Volk 6 |
| `music/audience-7.wav` | friendly words of race 7 | Freundliche Worte von Volk 7 |
| `music/audience-8.wav` | friendly words of race 8 | Freundliche Worte von Volk 8 |
| `music/audience-9.wav` | friendly words of race 9 | Freundliche Worte von Volk 9 |
| `music/audience-10.wav` | friendly words of race 10 | Freundliche Worte von Volk 10 |
| `music/audience-11.wav` | friendly words of race 11 | Freundliche Worte von Volk 11 |
| `music/audience-12.wav` | friendly words of race 12 | Freundliche Worte von Volk 12 |
| `music/audience-13.wav` | friendly words of race 13 | Freundliche Worte von Volk 13 |
| `music/hostile-1.wav` | hostile words of any race, first piece | Feindselige Worte, erstes Stück |
| `music/hostile-2.wav` | hostile words of any race, second piece | Feindselige Worte, zweites Stück |
| `music/hostile-3.wav` | hostile words of any race, third piece | Feindselige Worte, drittes Stück |

The number of a race is its place in the list of races at the beginning of a new game, counted from 1, in the English game.

## Sounds

| File | What it is | Was es ist |
|---|---|---|
| `sounds/click.wav` | a click on a line, a star, a switch | Klick auf eine Zeile, einen Stern, einen Schalter |
| `sounds/button.wav` | a click on a button with a picture | Klick auf einen Knopf mit Bild |
| `sounds/new-turn.wav` | a new turn is called | Ein neuer Spielzug beginnt |
| `sounds/volume.wav` | the sample when a volume was changed | Hörprobe nach dem Ändern einer Lautstärke |
| `sounds/menu-moves.wav` | main menu: the monitor moves in | Hauptmenü: Der Monitor fährt herein |
| `sounds/menu-stops.wav` | main menu: the monitor stops | Hauptmenü: Der Monitor hält an |
| `sounds/landing.wav` | a colony is founded: the landers come down | Neue Kolonie: Die Landefähren sinken |
| `sounds/touchdown.wav` | a colony is founded: a lander stands | Neue Kolonie: Eine Landefähre setzt auf |
| `sounds/boarding.wav` | a raid or a boarding | Überfall oder Entern |
| `sounds/engine.wav` | a ship starts its engine; also a walking tank | Ein Schiff startet sein Triebwerk; auch ein Panzer, der geht |
| `sounds/retreat.wav` | a ship leaves the battle | Ein Schiff verlässt den Kampf |
| `sounds/teleport.wav` | a ship jumps to another place | Ein Schiff springt an einen anderen Ort |
| `sounds/missile.wav` | missiles are launched | Raketenstart |
| `sounds/torpedo-1.wav` | a torpedo of the first kind | Torpedo der ersten Art |
| `sounds/torpedo-2.wav` | a torpedo of the second kind | Torpedo der zweiten Art |
| `sounds/torpedo-3.wav` | a torpedo of the third kind | Torpedo der dritten Art |
| `sounds/beam-1.wav` | beam weapon 1; also a rifle on the ground | Strahlwaffe 1; auch ein Gewehr am Boden |
| `sounds/beam-2.wav` | beam weapon 2 | Strahlwaffe 2 |
| `sounds/beam-3.wav` | beam weapon 3; also a rifle on the ground | Strahlwaffe 3; auch ein Gewehr am Boden |
| `sounds/beam-4.wav` | beam weapon 4 | Strahlwaffe 4 |
| `sounds/beam-5.wav` | beam weapon 5; also a rifle on the ground | Strahlwaffe 5; auch ein Gewehr am Boden |
| `sounds/beam-6.wav` | beam weapon 6 | Strahlwaffe 6 |
| `sounds/beam-7.wav` | beam weapon 7; also the beam that spins ships | Strahlwaffe 7; auch der Strahl, der Schiffe dreht |
| `sounds/beam-8.wav` | beam weapon 8 | Strahlwaffe 8 |
| `sounds/beam-9.wav` | beam weapon 9; also a rifle on the ground | Strahlwaffe 9; auch ein Gewehr am Boden |
| `sounds/beam-10.wav` | beam weapon 10 | Strahlwaffe 10 |
| `sounds/beam-11.wav` | beam weapon 11 | Strahlwaffe 11 |
| `sounds/beam-12.wav` | beam weapon 12; also a rifle on the ground | Strahlwaffe 12; auch ein Gewehr am Boden |
| `sounds/beam-other.wav` | three rare beam weapons | Drei seltene Strahlwaffen |
| `sounds/beam-stored.wav` | a beam out of a charged store | Ein Strahl aus einem geladenen Speicher |
| `sounds/shield-hit.wav` | a shield is hit | Treffer auf einen Schild |
| `sounds/shield-thrown-back.wav` | a beam that was thrown back hits a shield | Ein zurückgeworfener Strahl trifft einen Schild |
| `sounds/hull-hit.wav` | a beam gets through to the hull | Ein Strahl dringt bis zum Rumpf durch |
| `sounds/small-hit.wav` | a missile, a fighter or a soldier is hit | Treffer auf Rakete, Jäger oder Soldat |
| `sounds/explosion-small.wav` | a small ship breaks up, a bomb hits | Ein kleines Schiff zerbricht, eine Bombe trifft |
| `sounds/explosion-large.wav` | a large ship breaks up | Ein großes Schiff zerbricht |
| `sounds/explosion-long.wav` | sounds together with explosion-large | Klingt zusammen mit explosion-large |
| `sounds/blast.wav` | sounds together with blast-engine and blast-own | Klingt zusammen mit blast-engine und blast-own |
| `sounds/blast-engine.wav` | an engine blows up | Ein Triebwerk explodiert |
| `sounds/blast-own.wav` | a ship blows itself up | Ein Schiff sprengt sich selbst |
| `sounds/blast-area.wav` | a weapon that hits everything around | Eine Waffe, die alles ringsum trifft |
| `sounds/monster-1.wav` | a monster breaks up, first kind | Ein Monster vergeht, erste Art |
| `sounds/monster-2.wav` | a monster breaks up, second kind | Ein Monster vergeht, zweite Art |
| `sounds/monster-3.wav` | a monster breaks up, third kind | Ein Monster vergeht, dritte Art |
| `sounds/monster-4.wav` | a monster breaks up, fourth kind | Ein Monster vergeht, vierte Art |
| `sounds/monster-5.wav` | a monster breaks up, fifth kind | Ein Monster vergeht, fünfte Art |
| `sounds/missile-field.wav` | a field catches missiles | Ein Feld fängt Raketen ab |
| `sounds/cloak.wav` | a ship disappears or appears; also the field that holds ships | Ein Schiff verschwindet oder erscheint; auch das Feld, das Schiffe festhält |
| `sounds/spin.wav` | a ship is spun around | Ein Schiff wird herumgewirbelt |
| `sounds/web-flies.wav` | the web flies to a ship | Das Netz fliegt zu einem Schiff |
| `sounds/web-opens.wav` | the web opens around a ship | Das Netz öffnet sich um ein Schiff |

The beam weapons are counted in the order of the game's list of weapons.
