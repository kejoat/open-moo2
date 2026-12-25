# Comments and log lines (#316, #317)

One page, for everybody who writes code here. Formatting is clang-format's job. Worked examples: `src/sim/src/turn.cpp`,
`src/sim/src/economy_production.cpp`, `src/app/src/save_slots.cpp`.

## Comments

Short, in English, for a reader who does not know the file. As long as needed to understand the next lines, no longer.

- **File:** 1 to 5 lines at the top: what is in here, and where the rest is.
- **Function, type:** 1 to 3 lines at the declaration: what it does, what the arguments and the result mean, special cases. In
  the `.cpp` only what the header does not say; a helper without a declaration gets its line there. Nothing for what the name
  already says (`is_ai(player)`).
- **Block in a long function:** one line above it that says what the block does, so that the function can be read by its
  comments alone.
- **Line:** only for the surprising: a quirk of the original (with its address), an order that matters, a unit.
- Numbers from the original get a name (`constexpr int kTreasury = 0x32;`) or a comment.
- A comment that is no longer true is an error: change it together with the code. No history ("was X before"): git knows it.

| Bad | Good |
|---|---|
| `// loop over the ships` | `// Slots from the last to the first: the draws depend on the order.` |
| `// set mode to 5` | `// The slot is free again.` |
| ten lines on how the bug was found | `// The original counts the special once more here (docs/re/original-bugs.md).` |

## Log lines

`OPENMOO2_LOG_<LEVEL>("<module>", "...", values)` from `core/log.hpp`; module = folder of the source (`sim`, `app`, ...).

| Level | For | Example |
|---|---|---|
| ERROR | something the player wanted failed | save not written: file, reason |
| WARN | odd, but the program goes on | a value in the configuration file that is not valid |
| INFO | a step the player would recognise | game loaded, turn ended, battle fought |
| DEBUG | every order, decision and result, with its values | colony 12: item 7 done for 60, 4 left, next item -1 |
| TRACE | every other function: what it got, what came out | room for one more of race 8: false |

- **Who, where, how much:** the ids (empire, colony, ship, star) and the values that decided. In the turn code also the turn.
  Code without the turn relies on the lines `turn ... step ... begins` and `turn ... step ...:` around it.
- **Errors** name the file, id or value, what was expected, and what happens now.
- **One line per event**, written where the result is known. Who only passes an error on does not log it again.
- **Not logged:** getters, plain calculations whose caller logs the result, code that only lends tables, everything per
  pixel or per frame. A loop over many things gets one line with the sum.
- **Never in the log:** texts of the game (names of stars, leaders, technologies: use the id), what the player typed, whole
  files, passwords. The home folder becomes `~` by itself. Text from mods and foreign files goes through `log::untrusted`,
  which also cuts it. Control signs become numbers (`\x1b`) in every line by itself; what a program writes to the console
  goes through `log::printable` for the same reason (#1063).
- **No effect on the game:** a log line in `sim` reads only. No random draws, no changed state, no `if` around game code.
- **Free when off:** arguments are evaluated only when somebody takes the line, so expensive texts belong into the
  arguments (`joined(list)`), not into a variable before them.
- `OPENMOO2_LOG_SCOPE("area::step", "turn={}", turn)` marks what is running, for crash reports. For big steps, not for loops.

| Bad | Good |
|---|---|
| `"failed"` | `"slot 3 not written to ~/saves/SAVE3.omsave: disk full"` |
| `"entering add_building"` | `"colony 12 of empire 0: building 7 is finished (planet 31, star 6)"` |
| a line per colonist | `"colony 12: 3 colonists of race 2 have starved"` |

**Check for a change that is comments and log lines only:** compare the tokens of both versions without comments and log calls;
nothing else may differ.
