---
title: Colour blindness
description: How OpenMOO2 helps players who cannot tell some colours apart, where to switch the help on and what each choice changes.
sidebar:
  order: 4
---

The original game tells you many things with a colour alone: whose star it is, whose fleet is coming, whether a trip is
possible. The Remake can say the same with shapes, letters and dashes. **Classic** always looks like the original and has
none of this.

:::note[Development version]
There is no OpenMOO2 release to download yet (as of 2026-12-24). This page describes the current development version.
:::

## Switch it on

- **At the first start:** on the page after the import, click the line **Colour blindness** (or press `0`) until it shows
  your kind.
- **Later:** press `F10` for the settings, page **Accessibility**, first line. It works at once, also in a running game.
- **In the file** `openmoo2.ini`, without a `#` in front: `access_colour_sight = red_green` (or `blue_yellow`, `none`, `normal`).

| Choice | For whom | Signs beside the colours | Blue and orange lines |
| --- | --- | --- | --- |
| No help | the look of the original | off | off |
| Red-green | red, green and brown look alike (the most common kind) | on | on |
| Blue-yellow | blue and green, or yellow and pink look alike | on | off: green and red stay far apart for you |
| No colours | you see only light and dark | on | off: blue and orange are equally bright; the dashes help |

There are two kinds of red-green blindness. Both need the same help, so you do not have to know which one you have. You
can change the two switches below the choice one by one; the line then says **Custom**.

## What the signs show

Every empire colour has its own shape: red a square, yellow a triangle, green a diamond, white a ring, blue a plus, brown a
cross, purple a triangle on its tip, orange two bars. In a game with more than eight empires the others have a triangle
pointing left, one pointing right, an hourglass, the letter H and four dots.

- **New game:** the shape and the name of the colour stand at each banner.
- **Galaxy map:** the shape stands beside star names and fleets, a letter at each star names its class, and lines of others
  or to places you cannot reach are dashed. If you have the areas of the empires switched on, each area is strewn with its empire's shape.
- **Small star maps** (planets, colonies, fleets, leaders): an owned star is its owner's shape; stars without an owner stay
  small crosses.
- **Lists and boxes:** the shape marks the colonies of others in the planets list, flags and ships in the box of a star
  system, portraits, curves and headings.
- **Report on another race:** `(-)` behind a technology means that you do not have it.
- **Ships:** a cross marks a damaged system; the lost part of a damage bar is a thin line; a torpedo tube that still loads
  shows empty squares.
- **Sending colonists:** `!` before the name of a colony that is blockaded or has the plague.
- **Information screen:** numbers tie the columns of your expenses to the lines below them. Where several curves of the
  history end at the same place, their shapes stand side by side.
- **Battles:** shapes at ships, fighters and portraits; on the radar the ships of the others are crosses.

Only the picture changes: no rule, no result and no saved game.
