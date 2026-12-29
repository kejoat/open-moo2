# openmoo2-tool picture

Files for pictures of your own.

For players who put their own painting behind a scene ([`../design/own-pictures.md`](../design/own-pictures.md)). The command reads one picture (PNG,
JPEG, WebP, BMP, TGA or GIF) and never changes it.

## `picture windows`

Finds the round windows of a painted council hall and writes the text file that tells the game where the voters sit.

```
openmoo2-tool picture windows hall.png                      # shows the file
openmoo2-tool picture windows hall.jpg --out hall.txt       # writes it (--force: over an existing one)
openmoo2-tool --json picture windows hall.png
```

A window is an **even dark disc**, also seen from the side as an ellipse. A pixel belongs to one when all its colours are lighter than
`--dark` (14) and darker than `--light` (62) and differ by less than `--grey` (14). Thin dark lines that touch a disc are cut off. If windows are
missing, move these limits towards the colour of your discs.

The file, one line for each window, in the order of the seats (most votes first): from outside to inside, left and right in turn.

```
picture 1600 900
candidates 45
window 80 180 112 180 150
window 1519 180 112 180 -150
```

Above, the first two `window` lines stand for the whole list. **The game needs at least six windows** that are seen in the player's window; with fewer it
takes its usual hall. With fewer than six found, the tool says so (`warnings`) and still writes the file, so that you can add the lines.

`candidates N`: how many columns of the 640x480 screen the two candidates stand further to their side than in the original's hall, 0 to 110. A larger number
shows more of the middle of your picture between them.

A JPEG saved with little quality has spots in the discs. If windows are missing, save it with more quality or raise `--grey`.

`window X Y WIDTH HEIGHT LEAN`: middle and size in pixels; LEAN in thousandths, 0 = upright, above 0 = the right end lies lower. Lines with `#` are
comments. You may change the numbers and the order by hand.

Save the file as UTF-8 and let `--out` write it. In the old Windows PowerShell `>` writes UTF-16, which the game does not read.

| Field (`--json`) | Meaning |
|---|---|
| `picture`, `size` | the file and its size in pixels |
| `windows` | how many were found |
| `written` | the text file, with `--out` |
| `warnings` | only with fewer than six windows |

Error codes: `file-not-found`, `too-large` (256 MB), `io`, `bad-picture` (no picture of a [kind the game reads](../design/own-pictures.md#kinds-of-files), or a damaged one), `no-windows`, `output-exists`.
