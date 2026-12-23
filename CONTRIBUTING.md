# Contributing

This is a personal project. Contributions are welcome, but issues and pull requests may go unanswered.

## No game data

Never submit files from the original game or anything extracted or derived from it (images, sprites, sounds, music,
fonts, texts, saves, EXE dumps, disassembly or decompiler listings, memory dumps). Small hex excerpts, offsets and
formats described in your own words are fine. Never mention where a copy of the game came from; "own copy" plus
version and file hashes is enough. Screenshots of the running game (cropped or scaled DOSBox captures) may appear in
the documentation under `docs/screenshots/`, with the credit line "Screenshot: Master of Orion II: Battle at Antares
(c) 1996 Simtex / MicroProse".

## Code

How files, functions and blocks are commented, and what is logged at which level:
[`docs/coding-style.md`](docs/coding-style.md).

## Third-party work

Community patches and tools are references only: describe what you learned from them in your own words and credit
them, but never copy their code or text into this repository.

## Contributor License Agreement (CLA 1.0)

The project is released under the [AGPL-3.0-only](LICENSE) and also offered under commercial licenses (see
[COMMERCIAL.md](COMMERCIAL.md)). For that, the owner needs the rights to every contribution. Every contribution
therefore requires your agreement to the [CLA](CLA.md) (individuals) or the [entity CLA](CLA-entity.md) (companies and
organisations). The text is adapted from the Project Harmony agreements (CC BY 3.0).

**What the CLA does, in short:** you assign your copyright to the owner where the law allows it; where it does not
(for example in Austria and Germany), you grant the owner an exclusive, perpetual, worldwide, irrevocable,
sublicensable licence instead and do not assert moral rights as far as the law allows. The owner may license your
contribution under any terms, including the AGPL and commercial licences, and your contribution is also always
available to the public under the AGPL-3.0-only. You also grant a patent licence and promise that the work is yours,
contains no game data and no incompatible code.

**How to agree:**

- Individuals: put this line in the description of every pull request:

  > I agree to the OpenMOO2 CLA 1.0 (CLA.md)

- Entities: an authorised representative signs `CLA-entity.md` once (contact the repository owner, GitHub account
  `kejoat`); employees then use the line
  `I agree to the OpenMOO2 CLA-entity 1.0 (CLA-entity.md), entity: <name>` in their pull requests.

**What CI checks:** the workflow `cla.yml` fails a pull request from anyone but the owner when the description has no
agreement line. The CI also checks that every source file starts with the SPDX lines
`SPDX-License-Identifier: AGPL-3.0-only` and `SPDX-FileCopyrightText: 2026 kejo.at` (new files get them from the
template of the language: copy the first two lines of a neighbouring file) and that `LICENSE` is the unchanged
official AGPL-3.0 text. `CODEOWNERS` makes the owner the required reviewer of licence files, `.github/` and the CI
scripts.

**Never remove or change copyright or licence notices:** pull requests must not delete or alter the SPDX lines, the
files `LICENSE`, `COMMERCIAL.md`, `CLA.md`, `CLA-entity.md`, `THIRD_PARTY_NOTICES.md`, or any copyright or credit
line. Such changes are rejected without review.

Pull requests without the agreement line will not be merged.
