# 0002: License AGPL-3.0-only with commercial licenses

- Date: 2026-12-13
- Status: accepted (owner)

## Context

The repository was public without a license (all rights reserved). The owner wants the same model as the a4 project
(OpenA4): open source for the community, and a say in commercial use.

## Decision

- **AGPL-3.0-only** for all own code and documentation of this repository ([`LICENSE`](../../LICENSE)).
- **Commercial licenses** on request from the copyright holder ([`COMMERCIAL.md`](../../COMMERCIAL.md)).
- **Contributor agreement CLA 1.0** ([`CLA.md`](../../CLA.md) individuals, [`CLA-entity.md`](../../CLA-entity.md)
  entities; how to agree in [`CONTRIBUTING.md`](../../CONTRIBUTING.md)), reworked 2026-12-15 (#168, replaces the first
  "simple CLA" in which contributors kept their copyright): copyright assignment where the law allows, otherwise an
  exclusive, perpetual, worldwide, irrevocable, sublicensable licence; moral-rights waiver as far as allowed; outbound
  "any licence" plus always the AGPL-3.0-only; patent licence; warranty of origin; Austrian law. Based on the Project
  Harmony agreements (CC BY 3.0, credited in the texts). Owner: AGPL stays (C9).
- The original game's data is never covered; it is not part of the project.

## Reasons

- Same model as a4, chosen there after comparing GPL-3.0 + commercial, AGPL-3.0 + commercial, PolyForm
  Noncommercial and BSL: the AGPL also covers network use, stays OSI open source, and the commercial option keeps the
  owner's say in commercial use.

## Consequences

- Every source file starts with `SPDX-License-Identifier: AGPL-3.0-only` and `SPDX-FileCopyrightText: 2026 kejo.at`.
  CI (`scripts/ci/check_license_headers.py`, in the guard job) fails when a header is missing or `LICENSE` differs from
  the official AGPL-3.0 text; `scripts/ci/check_cla.py` (workflow `cla.yml`) requires the agreement line of CLA 1.0 in
  every pull request of a non-owner; `.github/CODEOWNERS` protects the licence files, `.github/` and `scripts/ci/`.
- The assignee in the CLA text is `{{OWNER_LEGAL_NAME}}` until the owner fills it in; an Austrian lawyer reviews the
  texts before 1.0.
- Dual licensing works only while the owner holds the relicensing rights, hence the CLA.
- Third-party code and libraries used later must be AGPL-compatible; community patches and tools are references only
  and never copied (see `docs/re/community-patches.md`, `docs/re/community-tools.md`).
- Text is not legal advice; legal review is recommended before commercial contracts.
