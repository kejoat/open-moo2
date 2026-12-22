# Encyclopedia (#305)

A comfort of the Remake (`encyclopedia`, on by default, off in Classic): one window for what the game explains. It only shows: no command, no random draw, nothing in a save.

## Opening it

- **H** on the galaxy map and the other main screens. The key can be changed (action `encyclopedia`,
  [`key-bindings.md`](key-bindings.md)).
- A **button under a help box** (right click) opens the page of that subject; H does the same. The help box itself is
  unchanged and closes as before. Records without a page get no button.

## Pages

| Area | From the player's data | Numbers from the rule tables |
|---|---|---|
| Technologies | help records, names, pictures; the applications the original's help lists by category | research field, cost |
| Buildings | help records, names, the technology's picture | cost, upkeep, the technology |
| Ship parts | names and records of the technologies, records of the weapon modifications | space, cost, damage, speed, range |
| Planets | help records of climate, gravity, minerals, size | food, population share, industry, size base |
| Races | help records, the stock picks | - |
| Abilities | help records of the race design's picks | pick costs and amounts |
| Game functions | help records | - |
| Rules | own short texts (English, German) | upkeep surcharges |

Numbers are those of the running game's rule set, so fixes and options are included. Ship values are the base values
before miniaturisation. The own texts say only what [`docs/re`](../re) marks as verified. Names, texts and pictures of
the game always come from the player's data; none are stored in the repository.

Typing searches as in the find window ([`find-and-notes.md`](find-and-notes.md)). Links lead to related pages; Left (or
Backspace with nothing typed) goes back.

## Code

`ui/encyclopedia_book` (pages), `ui/encyclopedia_screen`, `app/encyclopedia` (fills them). Tests: `tests/ui/encyclopedia_test.cpp` and, with
the player's data, `tests/app/encyclopedia_data_test.cpp`.
