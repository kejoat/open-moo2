// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The text form of a tactical battle state (docs/tools/tactical-state.md): named values, arrays and the record tables
// as hex, so a captured battle, a test case and later the tactical screen load the same thing. Pure parsing and
// formatting, no file access.
#include <charconv>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/tactical.hpp"

namespace openmoo2::sim {

namespace {

constexpr std::string_view kMagic = "openmoo2-tactical 1";

struct ArrayRef {
    std::string_view name;
    std::span<std::int16_t> s16;
    std::span<std::uint8_t> u8;
    std::span<std::int32_t> s32;
    std::size_t old = 0;  // places with 8 empires of an array per side; 0 = the array has no place per side
    // A named array of the state; only one of the three element types is set.
};

std::vector<ArrayRef> arrays(TacticalState& s) {
    constexpr auto kOldSides = static_cast<std::size_t>(kLayout8.sides());
    constexpr auto kOldFighters = static_cast<std::size_t>(kLayout8.slots) + 1;
    return {
        {"grid", s.grid, {}, {}, 0},
        {"turn_list", s.turn_list, {}, {}, 0},
        {"side_mode", {}, s.side_mode, {}, kOldSides},
        // The fixed arrays written to the text form.
        {"end_flags", s.end_flags, {}, {}, kOldSides},
        {"ordnance", {}, {}, s.combat.ordnance, static_cast<std::size_t>(kLayout8.side_slots())},
        {"fighter_bomb", {}, {}, s.combat.fighter_bomb_weapon, kOldFighters},
        {"fighter_beam", {}, {}, s.combat.fighter_beam_weapon, kOldFighters},
        {"layer", {}, {}, std::span<std::int32_t>(s.layer.data(), s.layer.size()), 0},
    };
}

struct TableRef {
    std::string_view name;
    RecordTable* table;
};

std::vector<TableRef> tables(TacticalState& s) {
    // A record table with its name in the text form.
    return {{"ships", &s.combat.ships},     {"stacks", &s.combat.stacks},           {"players", &s.combat.players},
            {"leaders", &s.combat.leaders}, {"campaign_ships", &s.combat.ship_tab}, {"colonies", &s.combat.colony_tab},
            {"planets", &s.planets}};
}

std::size_t array_size(const ArrayRef& a) {
    // The tables of the state, in the order they are written.
    return !a.s16.empty() ? a.s16.size() : !a.u8.empty() ? a.u8.size() : a.s32.size();
}

// The values of an array in the text of a battle: an array per side has more places in a game with 13 empires.
std::size_t text_size(const ArrayRef& a, bool wide) {
    return a.old != 0 && !wide ? a.old : array_size(a);
}

std::int64_t array_at(const ArrayRef& a, std::size_t k) {
    return !a.s16.empty() ? a.s16[k] : !a.u8.empty() ? a.u8[k] : a.s32[k];
}
// Element count, read and write of an array of any of the three types.

void array_set(const ArrayRef& a, std::size_t k, std::int64_t v) {
    if (!a.s16.empty()) {
        a.s16[k] = static_cast<std::int16_t>(s16(v));
    } else if (!a.u8.empty()) {
        a.u8[k] = static_cast<std::uint8_t>(v & 0xFF);
    } else {
        a.s32[k] = static_cast<std::int32_t>(v);
    }
}

std::vector<std::string_view> words(std::string_view line) {
    std::vector<std::string_view> out;
    std::size_t i = 0;
    // Splits a line at blanks.
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) {
            ++i;
        }
        const std::size_t start = i;
        while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '\r') {
            ++i;
        }
        if (i > start) {
            out.push_back(line.substr(start, i - start));
        }
    }
    return out;
}

// A whole word as a number; a hex digit's value or -1.
bool to_int(std::string_view w, std::int64_t& out) {
    const auto [p, ec] = std::from_chars(w.data(), w.data() + w.size(), out);
    return ec == std::errc{} && p == w.data() + w.size();
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

const char* const kHex = "0123456789abcdef";

}  // namespace

// Reads a battle state from text; an error names the line.
Expected<TacticalFile, std::string> parse_tactical_state(std::string_view text) {
    TacticalFile file;
    TacticalState& s = file.state;
    const auto values = tactical_values();
    const auto arrs = arrays(s);
    const auto tabs = tables(s);
    RecordTable* table = nullptr;
    std::string table_name;
    std::size_t pos = 0;
    int line_no = 0;
    bool magic = false;
    while (pos < text.size()) {
        const std::size_t end = text.find('\n', pos);
        const std::string_view line = text.substr(pos, end == std::string_view::npos ? text.size() - pos : end - pos);
        pos = end == std::string_view::npos ? text.size() : end + 1;
        ++line_no;
        const auto err = [&](const std::string& what) {
            return Unexpected{"tactical state line " + std::to_string(line_no) + ": " + what};
        };
        const auto w = words(line);
        if (w.empty() || w[0].starts_with('#')) {
            continue;
        }
        if (!magic) {
            if (line.substr(0, kMagic.size()) != kMagic) {
                return err("expected the header '" + std::string(kMagic) + "'");
            }
            magic = true;
            continue;
        }
        std::int64_t a = 0;
        std::int64_t b = 0;
        if (w[0] == "value" && w.size() == 3) {
            if (!to_int(w[2], a)) {
                return err("'" + std::string(w[2]) + "' is not a number");
            }
            if (w[1] == "rng") {
                s.combat.rng.set_seed(static_cast<std::uint32_t>(a));
                continue;
            }
            bool found = false;
            for (const TacticalValue& v : values) {
                if (v.name == w[1]) {
                    (v.field != nullptr ? s.*(v.field) : s.combat.*(v.combat)) = static_cast<int>(a);
                    found = true;
                }
            }
            if (!found) {
                return err("unknown value '" + std::string(w[1]) + "'");
            }
        } else if (w[0] == "array" && w.size() >= 3) {
            const ArrayRef* ar = nullptr;
            for (const ArrayRef& r : arrs) {
                if (r.name == w[1]) {
                    ar = &r;
                }
            }
            if (ar == nullptr) {
                return err("unknown array '" + std::string(w[1]) + "'");
            }
            const std::size_t given = w.size() - 2;
            if (given != text_size(*ar, false) && given != text_size(*ar, true)) {
                return err("array '" + std::string(w[1]) + "' needs " + std::to_string(text_size(*ar, false)) +
                           " values, has " + std::to_string(w.size() - 2));
            }
            for (std::size_t k = 0; k < given; ++k) {
                if (!to_int(w[k + 2], a)) {
                    return err("'" + std::string(w[k + 2]) + "' is not a number");
                }
                array_set(*ar, k, a);
            }
        } else if (w[0] == "table" && w.size() == 4) {
            table = nullptr;
            for (const TableRef& t : tabs) {
                if (t.name == w[1]) {
                    table = t.table;
                }
            }
            if (table == nullptr) {
                return err("unknown table '" + std::string(w[1]) + "'");
            }
            if (!to_int(w[2], a) || !to_int(w[3], b) || a != table->record_size() || b < 1 || b > 0x10000) {
                return err("table '" + std::string(w[1]) + "' needs record size " +
                           std::to_string(table->record_size()) + " and a count of 1..65536");
            }
            table_name = std::string(w[1]);
            *table = RecordTable(static_cast<int>(a), static_cast<int>(b));
        } else if (w[0] == "record" && w.size() == 3) {
            if (table == nullptr) {
                return err("a record outside a table");
            }
            if (!to_int(w[1], a) || a < 0 || a >= table->count()) {
                return err("record index '" + std::string(w[1]) + "' is outside table '" + table_name + "'");
            }
            const std::string_view hex = w[2];
            if (hex.size() != static_cast<std::size_t>(table->record_size()) * 2) {
                return err("record " + std::to_string(a) + " of '" + table_name + "' needs " +
                           std::to_string(table->record_size() * 2) + " hex digits");
            }
            for (int k = 0; k < table->record_size(); ++k) {
                const int hi = hex_value(hex[static_cast<std::size_t>(2 * k)]);
                const int lo = hex_value(hex[static_cast<std::size_t>(2 * k + 1)]);
                if (hi < 0 || lo < 0) {
                    return err("record " + std::to_string(a) + " of '" + table_name + "' has a bad hex digit");
                }
                table->w8(static_cast<int>(a), k, hi * 16 + lo);
            }
        } else if (w[0] == "effect" && w.size() == 4) {
            std::int64_t c = 0;
            if (!to_int(w[1], a) || a < 0 || a > 4 || !to_int(w[2], b) || !to_int(w[3], c) || b < 0 || b > 32767 ||
                c < 0 || c > 32767) {
                return err("effect needs a kind 0..4, a width and a frame count");
            }
            file.pictures[static_cast<std::size_t>(a)] = {static_cast<int>(b), static_cast<int>(c)};
        } else {
            return err("unknown line '" + std::string(w[0]) + "'");
        }
    }
    if (!magic) {
        return Unexpected{std::string("tactical state: the header '") + std::string(kMagic) + "' is missing"};
    }
    if (s.combat.count < 1 || s.combat.count > s.combat.ships.count()) {
        return Unexpected{"tactical state: count " + std::to_string(s.combat.count) + " does not match the " +
                          std::to_string(s.combat.ships.count()) + " ship records"};
    }
    OPENMOO2_LOG_TRACE("sim", "tactical state read: {} records, round {}, {} lines", file.state.combat.count,
                       file.state.round, line_no);
    return file;
}

// Writes a state as text; empty records are left out.
std::string format_tactical_state(const TacticalState& state, const EffectPictures& pictures) {
    TacticalState s = state;  // the views below need a mutable state; a copy keeps this one untouched
    std::string out(kMagic);
    out += "\n";
    for (const TacticalValue& v : tactical_values()) {
        out += "value " + std::string(v.name) + " " +
               std::to_string(v.field != nullptr ? s.*(v.field) : s.combat.*(v.combat)) + "\n";
    }
    out += "value rng " + std::to_string(s.combat.rng.seed()) + "\n";
    const bool wide = layout_of(s.combat.players).slots != kLayout8.slots;
    for (const ArrayRef& a : arrays(s)) {
        out += "array " + std::string(a.name);
        for (std::size_t k = 0; k < text_size(a, wide); ++k) {
            out += " " + std::to_string(array_at(a, k));
        }
        out += "\n";
    }
    for (const TableRef& t : tables(s)) {
        const RecordTable& tab = *t.table;
        out += "table " + std::string(t.name) + " " + std::to_string(tab.record_size()) + " " +
               std::to_string(tab.count()) + "\n";
        for (int i = 0; i < tab.count(); ++i) {
            const auto rec = tab.record(i);
            bool any = false;
            for (const std::uint8_t c : rec) {
                any = any || c != 0;
            }
            if (!any) {
                continue;
            }
            out += "record " + std::to_string(i) + " ";
            for (const std::uint8_t c : rec) {
                out += kHex[c >> 4U];
                out += kHex[c & 15U];
            }
            out += "\n";
        }
    }
    for (std::size_t k = 0; k < pictures.size(); ++k) {
        if (pictures[k].width != 0 || pictures[k].frames != 0) {
            out += "effect " + std::to_string(k) + " " + std::to_string(pictures[k].width) + " " +
                   std::to_string(pictures[k].frames) + "\n";
        }
    }
    return out;
}

// The first difference of two states as a sentence, empty when they are equal.
std::string compare_tactical_states(const TacticalState& got_c, const TacticalState& want_c) {
    TacticalState got = got_c;  // the views below need mutable states
    TacticalState want = want_c;
    for (const TacticalValue& v : tactical_values()) {
        const int g = v.field != nullptr ? got.*(v.field) : got.combat.*(v.combat);
        const int w = v.field != nullptr ? want.*(v.field) : want.combat.*(v.combat);
        if (g != w) {
            return "value " + std::string(v.name) + " is " + std::to_string(g) + ", want " + std::to_string(w);
        }
    }
    if (got.combat.rng.seed() != want.combat.rng.seed()) {
        return "random state is " + std::to_string(got.combat.rng.seed()) + ", want " +
               std::to_string(want.combat.rng.seed());
    }
    if (got.combat.fighters_aboard != want.combat.fighters_aboard) {
        return "the half-filled hangars differ";
    }
    const auto ga = arrays(got);
    const auto wa = arrays(want);
    for (std::size_t a = 0; a < ga.size(); ++a) {
        for (std::size_t k = 0; k < array_size(ga[a]); ++k) {
            if (array_at(ga[a], k) != array_at(wa[a], k)) {
                return "array " + std::string(ga[a].name) + "[" + std::to_string(k) + "] is " +
                       std::to_string(array_at(ga[a], k)) + ", want " + std::to_string(array_at(wa[a], k));
            }
        }
    }
    const auto gt = tables(got);
    const auto wt = tables(want);
    for (std::size_t t = 0; t < gt.size(); ++t) {
        const auto& gb = gt[t].table->bytes();
        const auto& wb = wt[t].table->bytes();
        if (gb.size() != wb.size()) {
            return "table " + std::string(gt[t].name) + " has " + std::to_string(gb.size()) + " bytes, want " +
                   std::to_string(wb.size());
        }
        for (std::size_t k = 0; k < gb.size(); ++k) {
            if (gb[k] != wb[k]) {
                const auto size = static_cast<std::size_t>(gt[t].table->record_size());
                return "table " + std::string(gt[t].name) + " record " + std::to_string(k / size) + " byte " +
                       std::to_string(k % size) + " is " + std::to_string(gb[k]) + ", want " + std::to_string(wb[k]);
            }
        }
    }
    return {};
}

}  // namespace openmoo2::sim
