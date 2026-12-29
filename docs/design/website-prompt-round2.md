# Website mockups, round 2 (issue #64)

*Done, history: the look is chosen and the site is built ([`website-plan.md`](website-plan.md)).*

Second round after the owner reviewed the 20 mockups of round 1 (`website-prompt.md`; all its hard rules, the
content, the information architecture and the two pages stay the same). Round 2 explores one direction in depth:
20 variations that combine what the owner liked.

## Owner feedback on round 1 (2026-12-16)

- **03 Clean Docs Dark:** liked the layout grid and the colour choice (deep navy, high-contrast accents).
- **13 Star Map:** really liked the design, the **star map** navigation and the **project status** panel. The buttons
  and the tiles do not look good enough.
- **05 Starfield Parallax:** liked the **starfield background effect**. Disliked the gradients and the big button
  designs ("looks a bit like generic Google material").
- **Width:** the site must not be narrow. The owner uses **ultrawide screens**; the site must use the space well
  instead of a tiny column. The **front page may be limited** in width so it looks composed.
- **Layout model:** like the a4 project's wiki (`C:\Repository\game-a4networks\website`, Astro Starlight; read-only):
  the **sidebar on the left, the main area centred** in the remaining space, not kept left with the rest of the
  monitor empty.

## Direction for all 20 variations

- Base: 03's grid and navy palette; 05's starfield as a subtle, calm background (parallax only on the home page or
  very gentle elsewhere; `prefers-reduced-motion` turns it off); 13's star map as the home navigation and its project
  status panel.
- Buttons and tiles: flat or outlined, crisp borders, small radius, clear hover/focus states; **no gradient fills, no
  big pill buttons**, no heavy shadows.
- Layout for docs pages: a fixed-width left sidebar; the main area is centred in the remaining width. Long text keeps
  a readable line length (about 70-90 characters), but the page uses the width: wide tables, formula blocks, code,
  comparison panels and card grids may grow wider than the text; the "On this page" table of contents sits at the
  right edge on wide screens; at ultrawide widths extra space goes to sensible places (wider media and tables, a
  second column for infobox and notes), never a narrow column with empty screen around it.
- The home page may use a limited, composed width (for example the star map and status panel centred).
- Check every page at **390, 1280, 1920, 2560 and 3440 px** wide.

## How the 20 differ

Each variation changes a few clear things so the owner can compare: the accent colour(s) on navy, the starfield
density and motion, the star-map style (orbital chart, constellation lines, grid sectors, minimal dots), where the
project status sits and how it looks, the sidebar style (tree, grouped headings, icons), the article's use of wide
screens (TOC rail, side infobox column, full-width tables), the heading typeface, and the tile and button style.
Name each variation and say in the gallery what it changes.

## Deliverables

`local/website-mockups/round2/` with the same structure as round 1 (`index.html` gallery, `NN-<slug>/index.html` and
`article.html`, `README.md` with the table and a top 3, `_build/`, `checks/`), reusing round 1's shared text
(`local/website-mockups/_shared/content.py`). Local only, never committed.
