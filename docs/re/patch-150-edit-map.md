# 1.50 patch: in-place code edits mapped to the change catalogue (issue #76)

Static classification, *hypothesis*. Input: the 273 in-place edit ranges of `ORION150.EXE` against 1.40b23 that are not
constants, hooks or retargets (116 rewrites, 11 rewrites next to an extension address, 69 branch changes, 77 instruction
removals; see [`patch-150.md`](patch-150.md) section 8.5). Each range is assigned to a **functional area** from the
routine it lies in (the routine's role, found in the local-only debug names), and each area to the catalogue entries of
[`community-patches.md`](community-patches.md) section 4 that fit it. The match is by area, not proven range by range:
a range is "probably part of" those entries. Addresses are code-object virtual addresses (`0x10000` base) of the first
changed byte. Kinds: R rewrite, B branch change, N removal (`nop`). No code or text of the patch is reproduced.

How to read it for Modern (#15): an area with many N/B ranges (removed checks, flipped conditions) is a behaviour fix to
re-implement as an option from the catalogue's description; an area with R ranges only is a formula or value change.

| Area | Catalogue entries (probable) | R | B | N | Ranges |
|---|---|---|---|---|---|
| interface, fleet screen, turn end, network messages | B7/B31/B51/D-ui | 28 | 18 | 19 | 65 |
| leaders and random events | B37/D27 | 23 | 5 | 10 | 38 |
| tactical combat flow, retreat, cloak, stasis | B13-B21/B33/B34/B36/B48/D24/D25 | 17 | 12 | 9 | 38 |
| colony production, buildings, build queue | B1/B12/B44/D16/D26 | 6 | 5 | 19 | 30 |
| map and new-game setup | D3/D2/D8/B41 | 10 | 3 | 6 | 19 |
| bombardment, satellites | B23/B24/D17/D18 | 12 | 2 | 2 | 16 |
| beam and weapon formulas, defensive fire | B16/B25/D20/D21 | 5 | 7 | 1 | 13 |
| missiles | B35/D22 | 5 | 4 | 2 | 11 |
| ship design and designs of the special fleets | B53/B39/D1/C10 | 4 | 3 | 4 | 11 |
| boarding and capture | B17/C13/D26 | 1 | 5 | 2 | 8 |
| research and tech tables | B26/B42/C9/D13 | 2 | 4 | 1 | 7 |
| strategic combat | B29/B54 | 5 | 0 | 0 | 5 |
| diplomacy, score | B32/B45/C6/C7 | 4 | 0 | 1 | 5 |
| fighter garrison / planet defences | B50/D17 | 2 | 0 | 1 | 3 |
| spy rules | B10/D28 | 2 | 0 | 0 | 2 |
| energy absorber | B15 | 0 | 1 | 0 | 1 |

One range in the program start-up path (the loader hook, section 8.2) is not an area edit.

## Ranges per area

- **interface, fleet screen, turn end, network messages**: 0x4a581B, 0x5b22bR, 0x727b8B, 0x729d7N, 0x73536R, 0x73b76N, 0x73bb2N, 0x73c31R, 0x73c37N, 0x73d7bR, 0x73d82N, 0x7458dR, 0x74632R, 0x74cffR, 0x74d0fN, 0x74d18N, 0x74d66R, 0x75f05R, 0x7734eR, 0x7a9bcB, 0x83433N, 0x863fcR, 0x86402N, 0x8b06eB, 0x90eb0N, 0x9592dR, 0xa288bR, 0xa2a8dR, 0xa31eeR, 0xb2598N, 0xb2d21N, 0xb33dfN, 0xb344bN, 0xb34daN, 0xb3ebdR, 0xb3effR, 0xb3f14R, 0xb89efN, 0xb8eaaB, 0xbf04aR, 0xbf05fR, 0xbf0a0N, 0xc2ef3R, 0xc6958B, 0xc6addR, 0xcd302R, 0xcdb8eB, 0xcee02B, 0xceeb7N, 0xe5020N, 0xf829cR, 0xf8c48R, 0xf939dR, 0xfe389R, 0x10b37dR, 0x1144b5B, 0x114992B, 0x114d5bB, 0x115156B, 0x115674B, 0x115f8dB, 0x11aacdB, 0x11c9b0B, 0x11cd2dB, 0x14860fB
- **leaders and random events**: 0x13128N, 0x206adB, 0x208f1R, 0x20e67R, 0x20e6dN, 0x20f59R, 0x215d7B, 0x21625R, 0x21783R, 0x2178aR, 0x21793R, 0x21800R, 0x21809R, 0x2181dR, 0x21824N, 0x21871R, 0x218a3B, 0x2337dR, 0x23394R, 0x2339aN, 0x92defN, 0x94d2cR, 0x94d32R, 0x94dc7R, 0x9506bR, 0x95071N, 0x950e8R, 0x950efN, 0x95518B, 0x97ebdR, 0x98289N, 0x9905eN, 0x992e8R, 0xc7790B, 0xc77c3R, 0xc77caN, 0xec2b2R, 0xec2f3R
- **tactical combat flow, retreat, cloak, stasis**: 0x35588N, 0x35662B, 0x35c22R, 0x39e81N, 0x3ee59B, 0x3f586R, 0x3f727R, 0x42bbfB, 0x42cd5R, 0x43889N, 0x4423cN, 0x445a7R, 0x448f4R, 0x448fcN, 0x44c68R, 0x44c6fR, 0x44e58R, 0x4543eB, 0x4590dR, 0x47831N, 0x48583N, 0x48ba5B, 0x48d11R, 0x49443R, 0x4b344B, 0x4b48bB, 0x4b6c8B, 0x4b875B, 0x4b8f8B, 0x4ba06B, 0x54f62N, 0xaf9e2N, 0xe71fcR, 0xff82eR, 0xffb69R, 0x12b777R, 0x12b77cB, 0x12b785R
- **colony production, buildings, build queue**: 0x56535N, 0x71e78R, 0x9af46B, 0x9af5fB, 0xaff8eN, 0xb01ceB, 0xb024dB, 0xb5c4bB, 0xbfdbbN, 0xc3bcdR, 0xc3bfdN, 0xcae52N, 0xcaee1N, 0xcaf63N, 0xcafe7N, 0xd06a3R, 0xd08eeR, 0xd2797N, 0xde056N, 0xde14bN, 0xde1bcN, 0xde609N, 0xdedc3N, 0xdfef3N, 0xe09c2N, 0xe09ceN, 0xe1550R, 0xe392eN, 0xe3bd1N, 0xed77dR
- **map and new-game setup**: 0x114b7R, 0x12759N, 0x7b123B, 0x7b12bR, 0x7b13cR, 0x7b207N, 0x7c29eR, 0x7cd1aR, 0xd27f7B, 0xe5459N, 0xe54aeN, 0xe5513N, 0xe5533N, 0xe6242R, 0xe6245R, 0xe62c2R, 0xe62c5B, 0xff6a7R, 0x12c52bR
- **bombardment, satellites**: 0x3a540R, 0x3a582B, 0x3a6adR, 0x420f2R, 0x420f9R, 0x42804R, 0x4295bB, 0x4ac58R, 0x4ad1eR, 0x4c76bR, 0x4c798R, 0x4c84eR, 0x4c852R, 0x4c858N, 0x4c871R, 0xe8914N
- **beam and weapon formulas, defensive fire**: 0x28cd0R, 0x29133B, 0x29380B, 0x35dd4B, 0x36ddaB, 0x36f6aB, 0x394abR, 0x394ccR, 0x3afd2N, 0x3b38aB, 0x42293R, 0x4229aR, 0x611f8B
- **missiles**: 0x28fc3B, 0x3a0e6R, 0x3cee0B, 0x3d166R, 0x3d710B, 0x3d73bB, 0x3d8fdR, 0x3d902N, 0x41fccR, 0x45208R, 0x4520fN
- **ship design and designs of the special fleets**: 0x31f9dR, 0x4d24aR, 0x550e6N, 0x565eeN, 0x5669dN, 0x60345R, 0x61760N, 0x6a7b6B, 0x6b75bR, 0x6ba64B, 0xb0d61B
- **boarding and capture**: 0x2c008B, 0x2c298B, 0x379b1R, 0x37f29B, 0x3840cN, 0x45c2bB, 0x45c68N, 0xe4dfcB
- **research and tech tables**: 0xdc2e6B, 0xe1f74B, 0xe4164B, 0xe44f5N, 0x10dc7dB, 0x10f7c5R, 0x10f7cbR
- **strategic combat**: 0x40433R, 0x404c0R, 0x40629R, 0x421bfR, 0x421c6R
- **diplomacy, score**: 0x4e810R, 0x4e83bR, 0x58f6eR, 0x8a6b5N, 0xe2861R
- **fighter garrison / planet defences**: 0x5f6c6R, 0x9d4cdN, 0x9d4d3R
- **spy rules**: 0x100b69R, 0x100b7aR
- **energy absorber**: 0x3b154B

## Findings and the order for Modern

1. **Highest value first (rule fixes with a clear catalogue text):** boarding and capture (B17, C13), bombardment and
   satellites (B23, B24), missiles (B35, D22), energy absorber (B15), strategic combat (B29, B54), colony production and
   build queue (B1, B12, B44: 19 removals, typical for removed free-cash paths), spy rules (B10).
2. **Large but diffuse:** tactical combat flow (38 ranges), leaders and events (38), interface and turn end (65). The
   interface group is mostly display and network-message changes (section 8.5) and not rule changes.
3. **Not a rule change for Classic:** every item here belongs to the 1.50 add-on; Classic (official 1.31) never takes them.
4. The per-range effect (old versus new behaviour) is not decoded for the whole list; decode one area at a time when
   the matching optional rule (#15) is implemented, starting with the area named in point 1, and compare with the live
   game (`ruletables.py live`) and the catalogue text.
