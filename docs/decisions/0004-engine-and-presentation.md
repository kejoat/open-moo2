# 0004: No engine: SDL3 and an own 640x480 indexed canvas; Classic and Modern presentation

- Date: 2026-12-13
- Status: accepted (owner, 2026-12-13); the game runs at 640x480 with 256 colours (confirmed by the headless captures of 1.31: all in-game screenshots are 640x480, startup text mode 720x400)
- Research: [`../design/remake-planning.md`](../design/remake-planning.md) section 3

## Context

MOO2 draws 640x480 screens with 256 colours (hypothesis, to verify). A faithful remake must match them pixel by
pixel (by palette index) in a reference mode, and should look good on today's monitors. a4 solved the same problem
with SDL3, an 8-bit indexed framebuffer and its own scaling rules (a4 ADRs 0001, 0007, 0015).

## Options considered

1. **Own engine on SDL3** (copy of a4's `platform` and `render`): window, input, audio device and final scaling from
   SDL3; the game draws into an indexed canvas like the original.
2. **Godot 4.6** (MIT; GDScript, C# or C++ via GDExtension): editor, UI toolkit, many export targets; but engine
   floats, own scaling and timing, palettes need shaders, the simulation would sit in a GDExtension anyway, headless
   parity tests and agent work in scene files are harder, no reuse.
3. C# frameworks (MonoGame, FNA), Bevy (Rust), raylib: tied to other languages or duplicating SDL3.
4. Unity, Unreal: proprietary runtimes, poor fit with the AGPL and with 8-bit drawing.

Modern presentation levels: (1) scaled classic, (2) widened classic (scrollable views use extra width), (3) hybrid
overlays in native resolution, (4) a new high-resolution UI.

## Decision

- **No game engine.** SDL3 only in the `platform` module; SDL_Renderer presentation with software fallback for
  headless runs; the optional a4 shader chain; Dear ImGui only for developer and debug tools.
- **Classic** (the original 1.31 only: no fixes, tweaks or mods, see ADR 0006): exactly 640x480, the original palettes, fonts and coordinates; the reference for pixel tests.
- **Modern (the default; owner, 2026-12-13: the program starts in Modern/Remake mode, Classic is chosen with the start parameter `--classic`, plus a separate "Classic" start menu shortcut as in a4):** native aspect ratio, whole-number zoom chosen from the screen height,
  optional smooth scaling and shaders; presentation **levels 1 and 2 for 1.0** (screens with a scrollable view use
  the extra width, all other screens centred with filled bars; nothing that is a rule, such as the tactical combat
  grid, gets bigger). Level 3 overlays for selected screens after 1.0; level 4 only on the owner's request.
- Input as a4 ADR 0007 (raw mouse, no acceleration, optional wheel and edge scrolling, Classic preset turns extras
  off).

## Reasons

- Pixel and palette fidelity are easiest when drawing like the original; every comparable vanilla-faithful remake
  does it this way.
- Reuse of a4's tested presentation code, including headless operation for CI and agents.
- Widening only where no rule depends on the visible area keeps Modern and Classic rule-identical (tested).

## Consequences

- An own small widget toolkit draws the original screens at their original coordinates (needed in any engine).
- Must be checked in RE: whether anything in the rules depends on what is on screen (a4 checked the same).
- Web/mobile ports stay possible through SDL3 but need a touch UI; not planned.

## Open questions for the owner

1. ~~Modern as default, Classic as an option~~: decided 2026-12-13 (above).
2. Open: should a new high-resolution UI (level 4) ever be a goal, or stay a mod topic?
