# 0007: Saves: original format plus a sidecar, old saves never break

- Date: 2026-12-13
- Status: proposed (partly decided 2026-12-13: Classic saves carry no options; the rest follows ADR 0003/0005)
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

## Proposed decision

- **Option 1.** The canonical save is the original's file, written byte-compatible; a sidecar next to it holds remake
  version, options, mods with versions and hashes, the random generator state if the original has no field for it,
  and view settings.
- Original 1.31 and 1.40b23 saves load (1.40b23 expected to share the format: to verify). 1.50-line saves: import
  later, best effort.
- Classic mode has no options or mods (owner, 2026-12-13, ADR 0006), so a Classic save always matches the original's
  rules. A save made in Classic without options or mods loads in the original 1.31 under DOSBox (tested). Saves with options
  or mods load there too but play with the original's rules; data the original cannot represent marks a save
  "remake only".
- **Old saves never break:** versioned sidecar, migrations, a save-compatibility test suite. A save from a newer
  release loads with a warning when possible and never crashes.
- Modern may offer more save slots and names; the files stay in the original format.
- Fallback: if the original format turns out unable to hold remake-only data, an own format is adopted (new ADR) and
  original saves stay importable.

## Reasons

- Players keep their existing games; remake saves stay usable in the original; save I/O follows directly from the
  mirrored simulation records (ADR 0005).

## Consequences

- RE phase 4 must decode the complete save, including the tail after the player table and any generator state.
- The save-compatibility suite starts with the first remake release that can save.
