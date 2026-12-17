# 0007: Saves: original format plus a sidecar, old saves never break

- Date: 2026-12-13
- Status: accepted (owner, 2026-12-13); amended 2026-12-15 (owner, open-decisions A6: Modern gets its own format) and
  2026-12-17 (the Remake format, issue #157)
- Research: [`../design/remake-planning.md`](../design/remake-planning.md) section 4.5

## Context

Players have saves from 1.31 and from the digital versions (1.40b23 EXE); many also from the 1.50 line, whose format
changed in 1.50.25 and stores the patch's config (third-party claim). The save layout is only partly known
([`../re/formats/save.md`](../re/formats/save.md), hypotheses). a4 used the original format plus a sidecar (a4 ADR
0006) with success.

## Options considered

1. **Original `SAVEn.GAM` read and written + a sidecar file** for what the original cannot hold.
2. Own format only, with an importer for original saves.
3. Both: own format by default, export to the original format on request.

## Decision

- **Option 1.** The canonical save is the original's file, written byte-compatible; a sidecar next to it holds remake
  version, options, mods with versions and hashes, the random generator state if the original has no field for it,
  and view settings.
- Original 1.31 and 1.40b23 saves load (1.40b23 expected to share the format: to verify). 1.50-line saves: import
  later, best effort.
- Classic mode has no mods and only bug-fix options (owner, 2026-12-15, ADR 0006); with none on, a Classic save matches the original's
  rules. A save made in Classic without options or mods loads in the original 1.31 under DOSBox (tested). Saves with options
  or mods load there too but play with the original's rules; data the original cannot represent marks a save
  "remake only".
- **Old saves never break:** versioned sidecar, migrations, a save-compatibility test suite. A save from a newer
  release loads with a warning when possible and never crashes.
- Modern may offer more save slots and names. ~~The files stay in the original format.~~ Changed by the owner on
  2026-12-15: Modern (Remake) saves in its own format (amendment below).
- Fallback: if the original format turns out unable to hold remake-only data, an own format is adopted (new ADR) and
  original saves stay importable.

## Reasons

- Players keep their existing games; remake saves stay usable in the original; save I/O follows directly from the
  mirrored simulation records (ADR 0005).

## Consequences

- RE phase 4 must decode the complete save, including the tail after the player table and any generator state.
- The save-compatibility suite starts with the first remake release that can save.

## Amendment 2026-12-15 / 2026-12-17: the Remake format (issue #157)

- **Owner decision 2026-12-15 (open-decisions A6):** Classic keeps the original's saves plus the sidecar (everything
  above stays valid for Classic). **Remake (Modern) gets its own save format** and loads original and community-patch
  saves; this is the "fallback" of the decision above, taken for Modern only.
- **1.31 and 1.40b23** share one save layout (verified 2026-12-16, batch 26): one reader and writer serve both.
- **The format** (design: [`../design/remake-save.md`](../design/remake-save.md)): a versioned container (`.omsave`,
  magic, major/minor version) of tagged sections: metadata (program version, rule set, overlays, options, mods, rules
  hash, origin of the game), named scalars, the generator state, the record tables with their own slot counts and
  record layout versions (room for larger galaxies and more players, #163), the blocks of the original's file that are
  not modelled as named data yet, the command journal, and a SHA-256 over the whole file. Critical and ancillary
  sections, kept unknown keys and migrations give the "old saves never break" rule of this ADR.
- **Import:** an original (or same-layout community-patch) save is read with the existing reader and converted; its
  sidecar's settings and the SHA-256 of the source file are recorded. **Export:** a Remake game that fits the
  original's limits is written back as a 1.31 file (byte-identical for an unchanged import) plus a sidecar with its
  settings. The 1.50.25+ layout stays a later, best-effort import (owner, C4).
- **In the program:** Modern games are written in the Remake format, Classic games as the original's file plus sidecar;
  `--load` reads both by content. In a Classic run an original save stays an original save; in a Remake run it is
  imported on load (rule choice offered once if it has no sidecar; first save is a `.omsave` of its own, never over the
  original; a file of another size, e.g. 1.50.25+, is refused with a message; #203, docs/design/remake-save.md).
