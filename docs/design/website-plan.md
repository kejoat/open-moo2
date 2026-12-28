# Website and player wiki: plan (issue #64)

Status: **decided** (owner decisions in section 9). Model: the a4 project's site (`website/` of `kejoat/open-atrain4`,
its ADR 0016). **Skeleton built 2026-12-16** in [`website/`](../../website/README.md): theme from the chosen mockup,
EN/DE, home with the star map and project status, install, supported versions, remake status, legal and imprint
pages; deploy workflow `.github/workflows/pages.yml` (deploys once Pages is switched on in the repository settings).

**First part of the player wiki 2026-12-23** (issue #64): 15 pages per language in the sections "Get started" (first game), "Player wiki"
(screens and keys, comforts, saving, galaxy), "Game mechanics" (nine pages of rules) and "Remake" (the two modes). A wiki page ends
with `PageNotes` (how and when checked, search words) and has at most one picture (`Screenshot`, files in `docs/screenshots/wiki/`).

## 1. Recommendation in short

- **Host:** GitHub Pages (free, no own server), `https://kejoat.github.io/open-moo2/`. A custom domain can be added
  later without changes to the content (one setting plus a DNS entry).
- **Generator:** Astro Starlight, the same as a4 (folder `website/`, Node 24, committed lockfile). Reuse a4's
  build scripts, workflow and the small helper components (`Status` tag, `Screenshot` with credit line, language
  switch, i18n check); take the a4 *look* only if the owner wants it, MOO2 can get its own colours.
- **Languages:** English at `/`, German at `/de/`, same file names in both trees; CI fails if a page exists in only
  one language.
- **Content:** player wiki from the agents' gameplay notes (reworded and reviewed), install and import guide, fan tools,
  RE notes for the curious, changelog, legal page.
- **Effort:** about 2 to 3 agent days for the skeleton, deploy and first pages; then wiki pages grow with the work.

## 2. Hosting and build

| Option | For | Against |
|---|---|---|
| **GitHub Pages + Actions (recommended)** | free, same repo, HTTPS, deploy from CI, custom domain possible, a4 already does it | public only (the repo is public anyway), 1 GB size soft limit (we stay far below) |
| Cloudflare Pages / Netlify | previews per PR | extra account and service |
| Own server | full control | the owner wants none |

Workflow `.github/workflows/pages.yml` copied from a4: runs only when `website/**` changes; pull requests build
only, `main` builds and deploys (`actions/deploy-pages`). Steps: `npm ci`, `npm run check` (types and EN/DE page
parity), `npm run build` (fails on broken internal links). Pages must be switched on once in the repository settings
(source: GitHub Actions). The job is light and runs on a hosted runner, not on the owner's VMs. It needs no game
data and must never get any (the `guard` job keeps checking).

## 3. Structure (sidebar groups)

As built (2026-12-16, `website/src/data/sections.json`): nine sections = the nine regions of the home page map, in
three rings. Play: Get started (install, supported versions), Player wiki, Game mechanics. Project: Remake, News, Fan
tools. Build: Modding, Internals (formats, RE notes), About (legal, imprint). Sections without pages show as planned.
The list below is the original proposal.

1. **Home**: what OpenMOO2 is, status, "needs your own copy of the game", links to Download and Wiki.
2. **Download and install**: releases (once the owner makes one), Windows and Linux packages, first start, Classic
   vs Modern mode, where the data folder is, troubleshooting.
3. **Your game copy / supported versions**: table of supported editions and how to find your copy (from
   `docs/tools/import.md`, `original/README.md`, `docs/re/install-layouts.md`): retail CDs and disc images, GOG,
   Steam, installs updated with the community 1.50 patch. Facts to state: GOG's "1.31" choice has the same game files
   as "1.40b", Steam has the same files as GOG, the official 1.31 patches. GOG and Steam are named only as supported
   versions (rule 1), never as the source of our copies; no archive or shop names beyond that; no hashes of the
   owner's copies beyond the neutral edition table.
4. **Fan tools**: one page per area as in `docs/tools/` (`openmoo2-tool import|lbx|...`, `openmoo2-viewer`), with
   examples and `--json` notes. Generated from or kept in step with `docs/tools/*.md` (see 6).
5. **Wiki, how the game works** (player view, own words, tags verified / hypothesis as in a4): economy and colonies,
   ship design and costs, combat, monsters and events, difficulty levels, galaxy map, diplomacy and leaders, tips and
   pitfalls, differences between versions 1.31 / 1.40b / 1.50.
6. **Behind the scenes (RE notes)**: file formats (LBX, saves, text, image, sound), executable layout, how the
   import and rule tables work; links to the specs in the repo for detail.
7. **Remake**: status, milestones, Classic vs Modern, optional fixes, roadmap (from `STATUS.md`/ADR 0013).
8. **Changelog / news**: one page per release (from release notes), plus the project status.
9. **Legal / About**: see 7.

## 4. Languages and keeping them in sync

- Starlight i18n: `src/content/docs/` English, `src/content/docs/de/` German, identical paths. Language switch in the
  masthead (a4 component), per page link to the other language.
- Rule: **a page is merged only with both languages** (a4 rule, enforced by `check-i18n`). English is written first;
  the German version is a translation by an agent, same structure, game terms taken from the game's own German
  terminology only where known from the player's own data, otherwise a neutral description. Do not quote game text.
- Drift: front matter field `translated_from: <commit>` in the German page; the check reports German pages older
  than their English source as warnings (not errors), so a fix to the English page triggers a task for the German one.
- Agents write both; the owner (German native) reviews the German pages of the first batch, later spot checks.

## 5. From gameplay notes to wiki pages

Raw material now: 14 notes in `local/tmp/*/gameplay-notes.md`, about 39 KB (not in the repo, git-ignored). They
group into wiki pages roughly as:

| Notes | Wiki page |
|---|---|
| rules-41, rules-48, ruletables-2 | ship design and costs, monsters, events, difficulty, pick costs |
| edits-140b, community-patches | differences between 1.31, 1.40b and 1.50; start options; known exploits (hypothesis) |
| galaxy-map, turncmp, savefields(-2) | galaxy map, turn order, what a save contains (RE notes) |
| lbx-gfx, lbx-text-sound, text-details, video-usage, watcom-dbg | RE notes: formats, videos, tooling |

Pipeline per page (one agent, then a reviewer agent, then the owner decides only on policy questions):

1. **Reword**: an agent writes the page in own words from the note, drops everything that is a game text, a long
   list copied from a table, a quote, or an image. Numbers and formulas are fine (rule 1), but long full tables of
   the game's values are summarised or linked to our own rule tables (docs), not pasted.
2. **Status tag** on each statement: verified (date, version) or hypothesis.
3. **Review step** (independent agent, rule 12): checks no game text, no provenance, no asset, tags set, both
   languages, claims against `original/README.md`. Findings become fixes before merge.
4. Pages that cite our own rule tables link to them, so the wiki and the remake share one source of values.

## 6. Screenshots and assets

Per rule 1: only curated cropped/scaled DOSBox captures of the running game, committed under `docs/screenshots/`
(source of truth, the website imports from there so there is one copy), always rendered with the credit line
"Screenshot: Master of Orion II: Battle at Antares (c) 1996 Simtex / MicroProse" (a `Screenshot` component prints it,
as in a4, so it cannot be forgotten). Never: sprites, portraits, backgrounds, fonts, logos, sounds, music, videos or
text dumps as separate files; no game texts. Own graphics (logo, diagrams, advisor-style pictures) must be drawn by us
and must not imitate the game's art closely. A CI check (extend `guard`) rejects images in `website/` that are not
in the screenshot list or in an own-art folder. Screenshots of the remake (headless runs with the owner's data) are
allowed on the same terms.

## 7. Legal page

- "Master of Orion" and the game are trademarks / property of their owners; OpenMOO2 is **not affiliated with or
  endorsed** by them; the game is still sold, **you need your own copy**, nothing of it is shipped here.
- Screenshot credit line (above); the project's code and docs are AGPL-3.0-only, commercial licences on request
  (`COMMERCIAL.md`), contributions under the CLA; fonts and libraries with their licences (`public/licenses/`).
- Imprint / privacy: a German site normally needs an imprint (Impressum) with the operator's contact; GitHub Pages
  collects visitor data on its side. Needs the owner's decision (9, item 5). Fonts and scripts are self-hosted.
  Since #1897 (decision S173) visits can be counted by GoatCounter and Google Analytics, only after a yes in a small box; both are off
  until their identifiers are entered (`website/README.md`, "Counting visits").
- No provenance anywhere (rule 1); GOG and Steam only as supported versions.

## 8. Effort and order

| Step | Effort |
|---|---|
| Skeleton: copy a4 setup, config, EN/DE, deploy workflow, legal, home, check scripts | 1 agent day |
| Install, supported versions, fan tools pages (EN+DE) from existing docs | 1 day |
| First wiki batch (ship design, versions, galaxy map) with review | 1 day |
| Look and feel / logo | optional, 0.5 to 1 day; first version can use a plain Starlight theme |
| Ongoing | each finished RE task adds or updates wiki pages (rule 5) |

Before a first public release the site only needs the home, supported versions and legal pages; the wiki can follow.

## 9. Owner decisions

1. ~~**Go for GitHub Pages + Astro Starlight as in a4?**~~ decided 2026-12-16: yes, `kejoat.github.io/open-moo2/` (a custom domain can follow).
2. ~~**When**~~: decided 2026-12-16: build now; content grows with the work.
3. ~~**Look**~~: decided 2026-12-16 after three mockup rounds: the base design is round 3's "02 Navy Iso Regions" (navy palette, isometric star map of irregular clickable regions with a corner legend, project status panel beside it, parallax starfield, a4-style left sidebar that never scrolls with a centred main area, no link underlines). The mockups and their builders are local (`local/website-mockups/round3/`); briefs in `website-prompt.md` and `website-prompt-round2.md`.
4. **German pages**: translated by agents, the owner reviews the first batch (recommendation, applied).
5. ~~**Imprint**~~: decided 2026-12-16: the owner, Johannes Skalla, with the project's e-mail address as the contact (decided 2026-12-23).
6. ~~**Hypothesis pages**~~: decided 2026-12-16: **verified content only**; hypotheses stay in the repo docs, not on the site.
7. **Milestone**: the owner answered "all": the site starts now (milestone 1.0 for the first version) and keeps growing with every later milestone.
