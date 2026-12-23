# Decisions page (issue #428)

The website's page **About > Decisions** (<https://kejoat.github.io/open-moo2/about/decisions/>) shows every open question
to the owner and, below, the solved ones. Its only source is
[`website/src/data/decisions.json`](../../website/src/data/decisions.json).

## Rules

1. **Asking:** a question is added to `open` in the same turn in which it is asked. Nothing is asked only in a chat.
   It has a number (`Q27`, never used twice), the issue, an explanation without technical words, at least two choices
   with what each one means, and a recommendation with its reason. `when` is `now` or `later`.
2. **Answering:** the entry leaves `open` at once and a new one comes first in `solved` (`S36`, date, what was decided,
   what it means for the game), in own words, never as a quotation. The issue gets a comment with the decision.
3. **Changing a decision:** a new solved entry; the old one says which entry replaced it.
4. English, short plain sentences, no texts of the game, no private data (the page is public).

Changes of the website alone go to `main` without a CI run; GitHub Pages shows them after a few minutes.

## Checks

- `py -3 -I website/scripts/check_decisions.py` finds missing fields, numbers used twice and recommendations without a
  choice; `--list` prints the open questions.
- The start of a session lists the open questions, and the check before a batch refuses faults in the file and every
  `fix` or `feat` commit without an issue number.
