# Own Tones: an example with sounds

A mod that replaces two sounds and one piece of music. The WAV files are not in the repository: a small script makes them out of sine waves.

```
python examples/mods/own-tones/make_tones.py
openmoo2-tool mod check examples/mods/own-tones
openmoo2-tool mod pack examples/mods/own-tones own-tones.ommod
```

Copy `own-tones.ommod` into the folder `mods` and switch it on in the window Mods. You hear it as soon as you close the window.

| File | In place of |
|---|---|
| `sounds/click.wav` | a click on a line, a star, a switch |
| `sounds/button.wav` | a click on a button with a picture |
| `music/ship-design.wav` | the music of the ship design; it loops |

The tool also names this page and the script as "left out": they are for people and do not go into the file. How such a mod is made:
[`docs/modding/sounds.md`](../../../docs/modding/sounds.md).

Licence: that of the project, AGPL-3.0-only ([`LICENSE`](../../../LICENSE)). A mod of your own may have any licence you like.
