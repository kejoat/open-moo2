# 0002: License AGPL-3.0-only with commercial licenses

- Date: 2026-12-13
- Status: accepted (owner)

## Context

The repository was public without a license (all rights reserved). The owner wants the same model as the a4 project
(OpenA4): open source for the community, and a say in commercial use.

## Decision

- **AGPL-3.0-only** for all own code and documentation of this repository ([`LICENSE`](../../LICENSE)).
- **Commercial licenses** on request from the copyright holder ([`COMMERCIAL.md`](../../COMMERCIAL.md)).
- **Simple project CLA** for contributions ([`CONTRIBUTING.md`](../../CONTRIBUTING.md)): contributors keep their
  copyright and grant the owner the right to relicense, which dual licensing needs.
- The original game's data is never covered; it is not part of the project.

## Reasons

- Same model as a4, chosen there after comparing GPL-3.0 + commercial, AGPL-3.0 + commercial, PolyForm
  Noncommercial and BSL: the AGPL also covers network use, stays OSI open source, and the commercial option keeps the
  owner's say in commercial use.

## Consequences

- Dual licensing works only while the owner holds the relicensing rights, hence the CLA.
- Third-party code and libraries used later must be AGPL-compatible; community patches and tools are references only
  and never copied (see `docs/re/community-patches.md`, `docs/re/community-tools.md`).
- Text is not legal advice; legal review is recommended before commercial contracts.
