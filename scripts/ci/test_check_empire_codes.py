# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of check_empire_codes.py with single lines and a small tree."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_empire_codes  # noqa: E402


class CheckEmpireCodesTest(unittest.TestCase):
    def found(self, line: str) -> bool:
        """Whether the check reports the line."""
        return bool(check_empire_codes.check_text(line))

    def test_raw_codes_are_found(self):
        for line in ("if (owner < 8) {", "if (o >= 0 && o < 8) {", "if (attacker == 0xA) {", "return p < 15 ? 0 : 1;",
                     "if (s_.defender_player > 8) {", "if (S.u8(i, sf::owner) > 9) {", "if (sh.i8(i, kShOwner) >= 8) {",
                     "if ((w & 0xF) == 9) {", "side = 8;", "if ((w & kPopRace) < 8) {", "v |= 1 << (owner & 7);",
                     "arr[p & 7U]", "S.w8(i, sf::owner, 8);", "S.w8(0, sf::original_owner, 8);", "Q.w8(slot, qf::owner, 9);",
                     "sh.w16(s, kShOwner, 0xA);", "constexpr int kControlSide = 11;", "    constexpr int kSide = 8;",
                     "constexpr int kFirst = 3, kGuardian = 9;", "constexpr std::int32_t kMonsterOwner = 10;"):
            with self.subTest(line):
                self.assertTrue(self.found(line))

    def test_other_numbers_pass(self):
        for line in ("if (lay.special(owner)) {", "for (int p = 0; p < 8; ++p) {", "if (turns < 10) {",
                     "if (owner == 3) {", "if (owner < 80) {", "x = bits >> (star & 7);", "// owner < 8 is an empire",
                     "if (race == 7) {  // not an empire: a menu row", "S.w8(i, sf::owner, side);",
                     "S.w8(i, sf::owner, 80);", "S.w8(i, sf::marines, 8);", "constexpr int kShOwner = 0x63;",
                     "constexpr int kInvaderSizes = 9;", "constexpr int kSides = kMostSides;",
                     "constexpr SpecialOwner kControlSide = SpecialOwner::monster_2;"):
            with self.subTest(line):
                self.assertFalse(self.found(line))

    def test_constants(self):
        # The colonies list took the people of empires 8 and 9 for androids and natives by such constants (#788).
        def found(text: str) -> bool:
            return bool(check_empire_codes.check_constants(text, {"kInHeader"}))

        for text in ("constexpr std::uint8_t kFarmerKind = 9, kFixedKind = 8;\nif (pop.empire == kFixedKind) {",
                     "constexpr std::uint8_t kStays = 9;\nif (row_at(row)->view.pops[*pop].empire == kStays) {",
                     "constexpr int kOther{0xA};\nreturn kOther <= fleet.owner;", "if (owner >= sim::kInHeader) {",
                     "if (S.u8(i, sf::owner) == kInHeader) {"):
            with self.subTest(text):
                self.assertTrue(found(text))
        for text in ("constexpr int kFew = 3;\nif (owner < kFew) {", "constexpr int kRows = 8;\nif (row < kRows) {",
                     "constexpr int kLate = 7;\nif (race == kLate) {", "if (owner == kNobody) {",
                     "constexpr int kLines = 8;\nfor (int p = 0; p < kLines; ++p) {", "if (lay.special_index(owner) >= kInHeader) {",
                     "if (p < kInHeader) {  // not an empire: a pixel", "// owner < kInHeader"):
            with self.subTest(text):
                self.assertFalse(found(text))

    def test_fields_per_empire(self):
        lists = ("kStarArrays{{{0x42, 1}}};\nkStarMasks{0x2A,\n 0x33};\nint kStarMaskArray = 0x2B;\n"
                 "kPlayerArrays{{{0x627, 1}}};\nkPlayerMasks{0xE60};\nkColonyArrays{{{0xB4, 2, 10, 15}}};\n")
        fields = check_empire_codes.field_offsets(lists)
        self.assertEqual(fields["star"], {0x42, 0x2A, 0x33, 0x2B})

        def found(text: str) -> bool:
            return bool(check_empire_codes.check_fields(text, fields, {"kShared": 0x33}))

        for text in ("x = s_.stars.u8(star, 0x42 + owner);", "auto& sr = s_.stars;\nsr.w8(star_of(c), 0x2A, 1);",
                     "constexpr int kMine = 0x33;\nts.stars.w8(\n    star, kMine, 1);", "stars.u8(s, mov::kShared)", "const RecordTable& T = s_.colony_tab;\nT.w16(c, 0xB4 + 2 * r, 0);",
                     "int kStarSeen = 0x33;\nb = star.raw[kStarSeen];",
                     "int kPlayerMet = 0x627;\nconst auto& me = s.players[v].raw;\nreturn me[save::kPlayerMet + n] != 0;"):
            with self.subTest(text):
                self.assertTrue(found(text))
        for text in ("x = s_.stars.u8_of(star, 0x42, owner);", "auto& st = x.stars;\nst.mask(star, 0x2A);", "s_.stars.u8(star, 0x28);",
                     "ships.u8(s, 0x42 + k);", "auto& st = s_.ships;\nst.u8(s, 0x42);", "stars.u8(star, 0x42);  // not an empire",
                     "int kPlayerMet = 0x627;\nconst auto& me = s.players[v].raw;\nreturn sim::empire_u8(me, kPlayerMet, n);",
                     "int kPlayerMet = 0x627;\nreturn list[kPlayerMet];"):
            with self.subTest(text):
                self.assertFalse(found(text))

    def test_rows_of_ai_tables(self):
        for line in ("v = t[static_cast<std::size_t>(ship * 8 + foe)];", "off = star * 0xA00 + p * 0x140 + turn * 4;",
                     "x = base[star * 0x31 + 1 + owner * 6];", "a.enroute[s * 80 + p * 10 + t] = 1;",
                     "visible.assign(s * 8, 0);", "c = a * row + b * 0x20 + p_ * 4;"):
            with self.subTest(line):
                self.assertTrue(check_empire_codes.check_tables(line))
        for line in ("v = t[rows.at(ship, foe)];", "x = r5 * 10 + s[0] * 4 + s[1] * 8 + s[2] * 16;", "return cost * 8;",
                     "const int o = b + kShWeapons + 8 * j;", "fleet.assign(static_cast<std::size_t>(fleet_row()) * e, 0);",
                     "const int mask = (1 << (owner & 31)) & fd_.rows.all();", "// ship * 8 + foe"):
            with self.subTest(line):
                self.assertFalse(check_empire_codes.check_tables(line))

    def test_bits_cut_to_eight(self):
        for line in ("const int mask = (1 << (owner & 31)) & 0xFF;",
                     "ext = static_cast<std::uint8_t>(ext | (1U << (o & 0x1F)));",
                     "if ((mask & ~(1U << (static_cast<unsigned>(owner) & 31U)) & 0xFFU) == 0) {"):
            with self.subTest(line):
                self.assertTrue(check_empire_codes.check_bits(line))
        for line in ("const int mask = (1 << (owner & 31)) & fd_.rows.all();", "np | ((1U << lay.special_index(s)) & 0xFF);",
                     "mask &= ~lay.side_bit(owner);"):
            with self.subTest(line):
                self.assertFalse(check_empire_codes.check_bits(line))

    def test_run_time_arrays_and_loops(self):
        for line in ("std::array<std::uint8_t, 8> interesting{};", "    std::array<SeatView, 8> views{};",
                     "for (int p = 0; p < 8; ++p) {", "for (int e = 0; e < num && e <= 7; ++e) {",
                     "known = static_cast<std::uint8_t>(sim::empire_mask(raw, kKnown));",
                     "if (!kLayout8.empire(owner)) {", "constexpr int kEmpires = 8;", "constexpr int kMostLine = 255, kMostEmpire = 7;",
                     "constexpr int kColonies = 250, kMaxPlayers = 13;",
                     "    std::vector<I> weights(8, 0);"):
            with self.subTest(line):
                self.assertTrue(check_empire_codes.check_run_time(line))
        for line in ("PerEmpire<std::uint8_t> interesting{};", "for (int k = 0; k < 8; ++k) {",
                     "for (int p = 0; p < ts.num_players; ++p) {", "std::array<int, 8> saved{};  // not an empire's: per slot",
                     "constexpr int kPlayerSlotCount = 8;", "constexpr int kPlayerRace = 0x25;",
                     "known = static_cast<EmpireMask>(sim::empire_mask(raw, kKnown));"):
            with self.subTest(line):
                self.assertFalse(check_empire_codes.check_run_time(line))
        # The eight colours of a letter are no empires, the rest counts in the drawing code too.
        self.assertFalse(check_empire_codes.check_run_time("std::array<std::uint8_t, 8> colours{};", arrays=False))
        self.assertTrue(check_empire_codes.check_run_time("for (int e = 0; e < 8; ++e) {", arrays=False))

    def test_tree(self):
        with tempfile.TemporaryDirectory() as tmp:
            lists = Path(__file__).resolve().parents[2] / check_empire_codes.FIELD_LISTS
            for name, text in {check_empire_codes.FIELD_LISTS: lists.read_text(encoding="utf-8"), "src/sim/src/a.cpp": "int x;\nif (owner < 8) {}\n", "src/ui/src/b.cpp": "std::array<std::uint8_t, 8> c;\nowner < 8\n", "src/other/c.cpp": "owner < 8\n",
                               "src/sim/include/empire_layout.hpp": "owner < 8\n"}.items():
                path = Path(tmp) / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(text, encoding="utf-8")
            problems = check_empire_codes.check(Path(tmp))
        self.assertEqual([p.split(" ")[0] for p in problems], ["src/sim/src/a.cpp:2:", "src/ui/src/b.cpp:2:"])

    def test_this_repository(self):
        self.assertEqual(check_empire_codes.check(Path(__file__).resolve().parents[2]), [])


if __name__ == "__main__":
    unittest.main()
