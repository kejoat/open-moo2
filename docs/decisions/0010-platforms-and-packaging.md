# 0010: Platforms Windows and Linux, packages as in a4, macOS optional

- Date: 2026-12-13
- Status: accepted (owner, 2026-12-13)
- Research: [`../design/remake-planning.md`](../design/remake-planning.md) section 7.1

## Context

a4 targets Windows and Linux with release packages (Inno Setup, AppImage) and keeps macOS compiling in CI only (a4
ADRs 0005, 0012, 0018). MOO2 players use all three desktop systems; the 1.50 patch's macOS path is said to be poorly
maintained (community claim). macOS release packages need signing and notarisation (a paid developer account).

## Options considered

1. Windows + Linux packages, macOS CI only (a4 model).
2. Windows + Linux + macOS packages.
3. Additionally Flatpak/Flathub (fheroes2 is there), mobile or web (SDL3 can, but needs a touch UI).

## Decision (owner, 2026-12-13: platforms as in a4)

- **Windows 10/11 x64 and Linux x64** (also Steam Deck) built and tested in CI, with release packages: Inno Setup
  (per-user, portable option) and AppImage, as a4 ADR 0018; one version number in CMake.
- **macOS** is only built in CI (no Mac available), not packaged or tested by us; it may fail without blocking.
  Option 2 (macOS packages) is not chosen.
- First start: the import screen (ADR 0001 sources); install and import fully scriptable without clicks.
- Player data in a per-user folder, optional portable mode (a4 ADR 0012).
- Flatpak, mobile and web: not before 1.0 (not chosen for now).

## Reasons

- Same, proven release path as a4; SDL3 keeps macOS cheap to compile, while packaging it costs money and testing.

## Consequences

- CI matrix as a4 (Windows MSVC, Linux GCC + Clang with sanitizers, macOS Clang build only).
  State 2026-12-26: Windows and Linux run with every batch; the macOS build is a workflow of its own (`macos.yml`, once
  a week and by hand, not part of the gate). It has not run yet, so whether the program compiles there is not known.

## Open questions for the owner

None: decided (macOS CI-only, no Flatpak for now).
