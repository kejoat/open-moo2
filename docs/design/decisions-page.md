# Decisions page (issue #428)

The website's page **About > Decisions** (<https://kejoat.github.io/open-moo2/about/decisions/>) shows every open question
to the owner and, below, the solved ones. Its only source is
[`website/src/data/decisions.json`](../../website/src/data/decisions.json).

## Rules

1. **Asking:** a question is added to `open` in the same turn in which it is asked. Nothing is asked only in a chat.
   It has a number (`Q27`, never used twice), the issue, an explanation without technical words, at least two choices
   with what each one means, and a recommendation with its reason. `when` is `now` or `later`.
   **Everything needed to decide stands in the question itself.** For foreign code, services or fonts: name, address,
   licence, newest version and last change with the date of the look-up, open problems, known security holes, how many people
   keep it up, what it cannot do, and the alternatives by name.
   **What one has to see gets pictures (`pictures`):** questions about looks show the choices or widths side by side, each with
   a sentence on what differs. Captures of the running program or test pictures (the note says which), as lossless WebP named
   `q11-...webp` in [`../screenshots/decisions/`](../screenshots/decisions/), with the credit line both pages add. A click fills the window with a picture, another one zooms in, the arrow
   keys go to the next one, Escape closes (`website/src/scripts/picture-view.js`, shared by both pages). When the
   question is solved, its pictures are deleted.
2. **Answering:** the entry leaves `open` at once and a new one comes first in `solved` (`S36`, date, what was decided,
   what it means for the game), in own words, never as a quotation. `website/scripts/decisions_solve.py` does it. The issue gets a comment with the decision.
3. **Changing a decision:** a new solved entry; the old one says which entry replaced it.
4. Every question about features means the Remake. Classic stays the original game with its optional bug fixes; a question
   about Classic says so in its title.
5. English, short plain sentences, no texts of the game, no private data (the page is public).

Changes of the website alone go to `main` without a CI run; GitHub Pages shows them after a few minutes.

## Answering by a click (issue #431)

The public page is only for reading. The desktop shortcut opens a second one at `http://127.0.0.1:4280/` that runs on the
owner's computer alone (`website/scripts/decisions_local.py`): the same questions, with choices to click and a field for a
note. It answers no other computer and no foreign website, and ends a day after it was last open (owner, 2026-12-25).

The answers lie in `local/decisions/` (git-ignored). They are not sent to a window or a session: the coordinating session
of this project, and no other, waits for them (`--wait` as a background task; `--pending` at its start and in the
regular check), marks them as read (`--read Q1 Q3`), repeats them in the chat and follows rule 2 above. An answer changed
after it was read counts as new.

## Checks

- `py -3 -I website/scripts/check_decisions.py` finds missing fields, numbers used twice and recommendations without a
  choice, missing pictures and left-over ones; `--list` prints the open questions.
- The start of a session lists the open questions, and the check before a batch refuses faults in the file and every
  `fix` or `feat` commit without an issue number.
- `py -3 -I website/scripts/test_decisions_local.py` tests the local page, foreign requests included.
