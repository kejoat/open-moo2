# Task: 20 visual mockups for the OpenMOO2 website and player wiki

*Done, history: the look is chosen and the site is built ([`website-plan.md`](website-plan.md)).*

Brief for the mockup agents of issue #64. The website plan is [`website-plan.md`](website-plan.md); this file only
decides the **look**. The owner picks a direction from the mockups; the chosen one is later ported to Astro Starlight
(the plan's recommended generator).

## Context

**OpenMOO2** is an open-source (AGPL-3.0) remake of *Master of Orion II: Battle at Antares* (1996) that runs with the
player's **own copy** of the original game. Site: `https://kejoat.github.io/open-moo2/` (GitHub Pages, English at `/`,
German at `/de/`). Facts the content must reflect (do not invent other features):

- Two modes: **Classic** = the original 1.31 rules, with a **bug-fix menu** (presets None / All / Recommended);
  **Remake** (the default) = Classic fixes plus rule changes and enhancements, each switchable before a game starts.
- Presentation: the original 640x480 screens, scaled; widescreen with letterbox bars; no new high-resolution UI in 1.0.
- Importer for the player's own copy: retail CDs and disc images (ISO, BIN/CUE, MDF/MDS), the GOG and Steam versions,
  the official 1.31 patches, installs updated with the community 1.50 patch. Nothing of the game is shipped.
- Hotseat multiplayer in 1.0; network play later. Mods and Lua scripting are planned (later).
- Fan tools ship with every release: `openmoo2-tool` (command line, `--json` output) and `openmoo2-viewer`.
- A large body of reverse-engineered mechanics (formulas, rule tables, AI, file formats), each fact marked
  **verified** (observed in the running original, with date and version) or **hypothesis**.
- Windows and Linux packages; macOS builds only in CI (not packaged).

## Hard rules (copyright, project policy)

- **No game content at all:** no images, logos, fonts, sounds or text from the game; **no real names** of races,
  technologies, ships, weapons, leaders, stars or monsters, no dialog or manual quotes. Invent neutral placeholders
  ("Race A", "Beam class II", "Star 17", "Hull size 3"). Draw starfields, panels, icons and ship silhouettes with CSS
  gradients and inline SVG; they must not imitate the game's art closely.
- Screenshot areas are labelled placeholder boxes that show the credit line
  "Screenshot: Master of Orion II: Battle at Antares (c) 1996 Simtex / MicroProse".
- Footer of every page: "Not affiliated with or endorsed by the owners of Master of Orion. You need your own copy of
  the game." plus licence (AGPL-3.0-only, commercial licences on request), GitHub link and an "Imprint" placeholder.
- Never say where a copy of the game came from; GOG and Steam appear only as supported versions.
- Placeholder formulas and numbers are labelled "illustrative placeholder".

## Deliverables (local only, never committed)

```
local/website-mockups/
  _shared/content.md       the text of both pages, written once; every mockup uses exactly this text
  index.html               gallery: one card per mockup (number, name, one-line concept, palette swatches, links to
                           both pages), filter buttons light/dark and docs-like/game-themed
  01-<slug>/index.html     home page
  01-<slug>/article.html   sample mechanics article
  ...                      up to 20-<slug>/
  README.md                table: #, name, concept, fonts (with licence and whether self-hostable), palette, nav
                           pattern, effort to port to Astro Starlight (low/medium/high), pros/cons, accessibility
                           notes; then the top 3 recommendation with reasons
  checks/                  headless screenshots used for the self-check (PNG, not for the owner)
```

Technical rules:

- Each page is self-contained HTML with inline CSS (+ minimal vanilla JS only for theme toggle, mobile menu, tabs,
  collapsible sidebar, search box focus). No build step, no frameworks, relative links only (works over `file://` and
  under a sub-path).
- Fonts: Google Fonts are allowed **for the mockups only**; the README names the font files and licences, because the
  real site self-hosts fonts (no external requests, no cookies).
- Responsive at 1440, 1280 and 390 px; the sidebar collapses on mobile.
- Accessible: WCAG AA contrast for body text, visible focus states, semantic HTML, 16-18 px body text also on the
  retro themes, `prefers-reduced-motion` respected (scanlines, parallax, glows off).

## Information architecture (identical in every mockup)

1. **Home**
2. **Get started**: Requirements; Download and install (Windows, Linux); Your game copy (supported versions,
   importing, verification); First start; Settings (Classic or Remake, bug-fix menu, scaling and widescreen, audio,
   controls); Troubleshooting and FAQ
3. **Playing** (wiki): New player guide; Races and custom races; Planets and colonies; Economy (food, industry,
   research, money); Technology; Ship design; Combat; Diplomacy and espionage; Leaders; Monsters and events; Victory;
   Strategy
4. **Game mechanics** (the deep RE section, the "crown jewel"): How we know (method, verified vs hypothesis); Combat
   formulas; Population and growth; Production and morale; Research costs; Pollution; Galaxy generation; AI;
   Random numbers; Known original bugs (and the Classic bug-fix menu); File formats (saves, LBX archives, rule tables)
5. **Remake**: Classic and Remake; Rule options; Roadmap; Differences between 1.31, 1.40 and 1.50
6. **Fan tools**: `openmoo2-tool` areas (import, lbx, image, text, sound, save); `openmoo2-viewer`; JSON output
7. **Modding** (planned): Overview; Mod structure; Load order; Data reference; Scripting; Examples (placeholders)
8. **Multiplayer**: Hotseat; Network play (planned)
9. **Development**: Building from source; Architecture; Contributing (CLA); Changelog
10. **About**: Credits; Legal and licence; Imprint

Global elements in every mockup: search box, light/dark toggle (at least on docs-style themes), **EN/DE language
switch**, version selector (`v0.9 / dev`), "Edit on GitHub", breadcrumbs, prev/next links, footer as above.

## Page 1: home (`index.html`)

- Hero: name, one-line pitch, primary button "Download", secondary "Install guide" and "How the game works", version
  and date, "needs your own copy" note, GitHub stars placeholder.
- Feature strip (6): Classic mode with bug-fix menu, Your own game copy, Fan tools, Deep mechanics, Hotseat,
  Open source.
- "Start here" cards for 4 audiences: new players, veterans of the original, modders and tool users, contributors.
- "Deep mechanics" teaser: 3 featured articles with a one-line hook each.
- "Latest changes" (3 entries) and a "Project status" card (milestones done/partly/open).
- Screenshot placeholder area (labelled boxes with the credit line).

## Page 2: sample article (`article.html`)

Title **"Beam weapon hit chance and range"** (Game mechanics > Combat formulas). It must show:

- Breadcrumbs, left navigation with the current page highlighted, right "On this page" table of contents.
- Metadata line: last updated, verified for version 1.31, a **status badge** (Verified / Hypothesis; show both kinds
  somewhere on the page), "Source: reverse-engineered from ORION2.EXE (1.31)".
- Intro paragraph and a **formula block** (styled HTML or MathML), labelled "illustrative placeholder", e.g.
  `hit% = base + (attack - defence) x 10`.
- **Classic vs Remake** comparison (tabs or two columns), including "Classic with the bug-fix menu set to None".
- Data table (range bands vs damage %) with zebra rows and a sticky header.
- Callouts: Note, Tip, Warning and a distinctive **"Original bug"** style.
- Collapsible "How we found this" section with a short pseudo-C block (own pseudo code, not decompiler output).
- "Rule table" section: a sample of our own rule-table format with a file path like
  `data/rules/classic-1.31/combat.rules`, syntax-highlighted with simple CSS classes.
- Infobox summarising the weapon class (placeholder values).
- "See also", prev/next navigation, "Edit this page on GitHub".

## The 20 design directions (each clearly distinct)

1. **Galactic Archive**: dark sci-fi docs with bevelled bronze/gold panel frames, a nod to mid-90s 4X interfaces
   without copying them
2. **Clean Docs Light**: modern white docs, generous whitespace
3. **Clean Docs Dark**: like 2, deep navy, high-contrast accents
4. **CRT Terminal**: phosphor green/amber monospace, subtle toggleable scanlines, ASCII dividers
5. **Starfield Parallax**: CSS starfield hero, glassy content panels
6. **Classic Wiki**: MediaWiki-like layout, infoboxes and dense tables, cleaner and ad-free
7. **Blueprint**: blue grid paper, white technical line art, engineering annotations
8. **Encyclopedia Galactica**: book-like serif typography, drop caps, two-column reference feel
9. **Alien Organic**: purple/teal, organic curves, unusual but readable display font for headings
10. **Military Briefing**: dossier style, stamps, redaction bars as decoration, tabbed folders
11. **Brutalist Docs**: raw borders, big type, high contrast, no rounded corners
12. **Minimal Monochrome**: almost no colour, typographic hierarchy, one accent
13. **Star Map Navigation**: home navigation as an interactive star map (sections = star systems); article stays
    conventional
14. **Holo Glass**: frosted glass, soft glows, gradient borders (AA contrast kept)
15. **Pixel Retro**: pixel font for headings, chunky 8/16-bit borders, modern body font
16. **Data Dense / Developer**: compact three-column layout, keyboard hints, API-reference look
17. **Magazine / Editorial**: big image placeholders, editorial grid, feature cards
18. **Command Console**: dashboard home with status panels (release, CI, milestones), HUD lines
19. **Parchment Codex**: warm paper tones, ink-style SVG illustrations, old printed strategy-manual feel
20. **Hybrid Recommended**: the best synthesis of the others for a long-lived wiki that ports cleanly to Starlight

Per mockup: a palette of 5-7 colours as CSS custom properties, a font pairing (heading, body, mono) and a navigation
pattern (top bar + sidebar, mega menu, tabs, command palette, star map ...). Vary layout, navigation, typography and
density, not only colours.

## Quality bar and self-check

- All 20 look finished and intentional, not recolours of one template.
- Same text in all mockups (from `_shared/content.md`).
- Check every page headless (Microsoft Edge `--headless --screenshot --window-size=1440,900` and `390,844`, output to
  `checks/`; no visible windows; read the PNGs with the Read tool) and fix overflow, contrast and broken links. The
  gallery links to all 40 pages.
- README: top 3 for a long-lived bilingual community wiki, judged on readability of long mechanics articles, effort
  to port to Starlight, and maintainability.
