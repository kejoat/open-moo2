// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The generated field tables of the save format (save/fields.hpp) on a synthetic save (synthetic_save.hpp).
#include "openmoo2/save/fields.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <fstream>

#include "../test_tmp.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;
namespace fs = std::filesystem;

namespace {

// Parses the image as a save.
SaveFile parse_ok(const Bytes& bytes) {
    auto parsed = parse_save(bytes, "synthetic");
    REQUIRE(parsed.has_value());
    return std::move(parsed).value();
}

// True when two fields share a byte.
bool overlaps(const FieldDef& a, const FieldDef& b) {
    return a.offset < b.offset + b.size && b.offset < a.offset + a.size;
}

// A value for `f` that differs from the current one and is valid for it.
std::int64_t other_number(const FieldDef& f, std::int64_t current, bool table_count) {
    if (table_count) {
        return current - 1;  // a table count must stay within its table
    }
    const int bits = 8 * f.size;
    const std::int64_t mask = (std::int64_t{1} << bits) - 1;
    const std::int64_t flipped = (current ^ mask) & mask;  // all bits inverted (unsigned view)
    if (f.kind == FieldKind::signed_int) {
        return flipped >= (std::int64_t{1} << (bits - 1)) ? flipped - (std::int64_t{1} << bits) : flipped;
    }
    return flipped;
}

}  // namespace

TEST_CASE("save fields: the generated tables are consistent", "[save][fields]") {
    CHECK(regions().size() >= 25);
    for (const RegionDef& r : regions()) {
        INFO(r.name);
        CHECK(find_region(r.name) == &r);
        CHECK_FALSE(r.fields.empty());
        for (const FieldDef& f : r.fields) {
            INFO(f.name);
            CHECK(f.offset + f.size <= r.element_size);
            CHECK(find_field(r, f.name) == &f);
            if (f.kind == FieldKind::unsigned_int || f.kind == FieldKind::signed_int) {
                CHECK(f.size >= 1);
                CHECK(f.size <= 8);
            }
        }
    }
    CHECK(find_region("nope") == nullptr);
    CHECK(find_field(*find_region("colony"), "nope") == nullptr);
}

TEST_CASE("save fields: every field of every region can be set, read back and touches only its own bytes",
          "[save][fields]") {
    const Bytes base = test::synthetic_save_bytes(11);
    SaveFile file = parse_ok(base);
    std::size_t checked = 0;
    for (const RegionDef& r : regions()) {
        std::vector<std::size_t> indexes{0, r.count - 1};
        indexes.erase(std::unique(indexes.begin(), indexes.end()), indexes.end());
        for (const std::size_t index : indexes) {
            for (const FieldDef& f : r.fields) {
                INFO(r.name << "[" << index << "]." << f.name);
                const auto before = get_field(file, r.name, index, f.name);
                REQUIRE(before.has_value());
                const std::uint64_t at = r.start + static_cast<std::uint64_t>(index) * r.element_size + f.offset;
                const bool table_count = r.name == "planet_count" || r.name == "star_count" ||
                                         r.name == "player_count" || r.name == "ship_count";
                SaveFile edited = file;
                FieldValue want;
                if (f.kind == FieldKind::text) {
                    const std::string text = before->text == "Zq" ? "Yp" : "Zq";
                    REQUIRE_FALSE(set_field_text(edited, r.name, index, f.name, text).has_value());
                    want.text = text;
                } else if (f.kind == FieldKind::hex) {
                    std::string text = before->text;
                    for (char& c : text) {
                        c = c == 'a' ? '5' : 'a';
                    }
                    REQUIRE_FALSE(set_field_text(edited, r.name, index, f.name, text).has_value());
                    want.text = text;
                } else {
                    want.number = other_number(f, before->number, table_count);
                    REQUIRE_FALSE(set_field(edited, r.name, index, f.name, want.number).has_value());
                }
                const auto out = serialize_save(edited);
                REQUIRE(out.has_value());
                REQUIRE(out->size() == base.size());
                // Nothing outside the field changed.
                for (std::size_t i = 0; i < base.size(); ++i) {
                    if ((*out)[i] != base[i]) {
                        REQUIRE(i >= at);
                        REQUIRE(i < at + f.size);
                    }
                }
                // The value reads back (unless another field shares bytes with this one).
                const bool shared =
                    std::ranges::any_of(r.fields, [&](const FieldDef& o) { return &o != &f && overlaps(o, f); });
                if (!shared) {
                    const auto after = get_field(edited, r.name, index, f.name);
                    REQUIRE(after.has_value());
                    CHECK(after->number == want.number);
                    CHECK(after->text == want.text);
                    // And the file read again from the written bytes says the same (every 7th field: parsing is slow).
                    if (checked % 7 == 0) {
                        const SaveFile reread = parse_ok(*out);
                        CHECK(get_field(reread, r.name, index, f.name)->number == want.number);
                        CHECK(get_field(reread, r.name, index, f.name)->text == want.text);
                    }
                }
                ++checked;
            }
        }
    }
    CHECK(checked > 2000);
}

TEST_CASE("save fields: typed members and fields by name agree", "[save][fields]") {
    Bytes b = test::synthetic_save_bytes(3);
    SaveFile s = parse_ok(b);
    CHECK_FALSE(set_field(s, "colony", 4, "growth_race3", -77).has_value());
    CHECK(s.colonies[4].growth_race[3] == -77);
    CHECK_FALSE(set_field(s, "player", 2, "treasury_bc", 4000000000LL).has_value());
    CHECK(s.players[2].treasury_bc == 4000000000U);
    CHECK_FALSE(set_field_text(s, "player", 1, "race", "Tester").has_value());
    CHECK(s.players[1].race == "Tester");
    CHECK_FALSE(set_field(s, "planet_count", 0, "planet_count", 17).has_value());
    CHECK(s.planet_count == 17);
    CHECK_FALSE(set_field(s, "header", 0, "stardate_x10", 35010).has_value());
    CHECK(s.header.stardate_x10 == 35010);
    // A typed edit is visible by name as well.
    s.ships[7].x = 321;
    CHECK(get_field(s, "ship", 7, "x")->number == 321);
    // The typed lists and the dump list agree.
    const auto fields = describe(s.colonies[4]);
    CHECK(std::ranges::any_of(fields, [](const FieldValue& f) { return f.name == "growth_race3" && f.number == -77; }));
    const auto region = describe_region(s, "colony", 4);
    REQUIRE(region.has_value());
    CHECK(region->size() == fields.size());
}

TEST_CASE("save fields: shield and parsecs of a ship and of a design have their own names (#1679)", "[save][fields]") {
    SaveFile s = parse_ok(test::synthetic_save_bytes(3));
    // docs/re/ship-design.md: +0x12 the shield, +0x14 the parsecs a turn; the designs begin at +0x326 of a player.
    REQUIRE_FALSE(set_field(s, "ship", 3, "shield", 2).has_value());
    REQUIRE_FALSE(set_field(s, "ship", 3, "parsecs", 5).has_value());
    CHECK(s.ships[3].raw[0x12] == 2);
    CHECK(s.ships[3].raw[0x14] == 5);
    REQUIRE_FALSE(set_field(s, "player", 1, "design2_shield", 4).has_value());
    REQUIRE_FALSE(set_field(s, "player", 1, "design2_parsecs", 6).has_value());
    CHECK(s.players[1].raw[0x326 + 2 * 99 + 0x12] == 4);
    CHECK(s.players[1].raw[0x326 + 2 * 99 + 0x14] == 6);
}

TEST_CASE("save fields: the tail tables are named too", "[save][fields]") {
    SaveFile s = parse_ok(test::synthetic_save_bytes(4));
    CHECK_FALSE(set_field(s, "turn_counter", 0, "turn_number", 33).has_value());
    CHECK(s.tail[0x31C06 - kTailOffset] == 33);
    CHECK_FALSE(set_field(s, "event", 35, "amount_a", -5).has_value());
    CHECK(get_field(s, "event", 35, "amount_a")->number == -5);
    CHECK_FALSE(set_field(s, "leader", 66, "status", 4).has_value());
    CHECK(s.star_gap[66 * 59 + 57] == 4);
    CHECK_FALSE(set_field_text(s, "leader", 0, "name", "Alpha").has_value());
    CHECK(get_field(s, "leader", 0, "name")->text == "Alpha");
    CHECK(get_field(s, "council", 0, "next_council_turn").has_value());
}

TEST_CASE("save fields: errors name the region, record, field and value", "[save][fields]") {
    SaveFile s = parse_ok(test::synthetic_save_bytes(5));
    const SaveFile before = s;
    const auto too_big = set_field(s, "colony", 3, "planet", 70000, "x.gam");
    REQUIRE(too_big.has_value());
    CHECK(too_big->code == SaveErrorCode::value_out_of_range);
    CHECK(too_big->offset == kColonyOffset + 3 * kColonySize + 2);
    CHECK(too_big->message.find("colony[3].planet") != std::string::npos);
    CHECK(too_big->message.find("70000") != std::string::npos);
    CHECK(too_big->message.find("u16") != std::string::npos);
    CHECK(too_big->message.find("x.gam") != std::string::npos);
    const auto negative = set_field(s, "colony", 3, "planet", -1);
    REQUIRE(negative.has_value());
    CHECK(negative->message.find("0..65535") != std::string::npos);
    const auto small = set_field(s, "colony", 3, "growth_race0", -40000);
    REQUIRE(small.has_value());
    CHECK(small->message.find("-32768..32767") != std::string::npos);

    const auto long_text = set_field_text(s, "star", 1, "name", "this name is far too long");
    REQUIRE(long_text.has_value());
    CHECK(long_text->code == SaveErrorCode::value_out_of_range);
    CHECK(long_text->message.find("star[1].name") != std::string::npos);
    CHECK(long_text->message.find("at most 14") != std::string::npos);
    CHECK(set_field_text(s, "star", 1, "name", std::string_view("a\0b", 3)).has_value());
    CHECK(set_field_text(s, "colony", 0, "planet", "text").has_value());                   // a number field
    CHECK(set_field(s, "star", 0, "name", 5).has_value());                                 // a text field
    CHECK(set_field_text(s, "player", 0, "history0", "abc").has_value());                  // wrong digit count
    CHECK(set_field_text(s, "player", 0, "history0", std::string(700, 'g')).has_value());  // not hex

    CHECK(set_field(s, "nope", 0, "x", 1)->code == SaveErrorCode::unknown_field);
    CHECK(set_field(s, "colony", 0, "nope", 1)->code == SaveErrorCode::unknown_field);
    CHECK(set_field(s, "colony", 250, "owner", 1)->code == SaveErrorCode::unknown_field);
    CHECK(get_field(s, "colony", 250, "owner").error().message.find("colony[250]") != std::string::npos);
    CHECK(get_field(s, "event", 36, "state").error().code == SaveErrorCode::unknown_field);
    CHECK(describe_region(s, "nope", 0).error().code == SaveErrorCode::unknown_field);

    // A save without tail has no tail tables.
    const Bytes whole = test::synthetic_save_bytes(5);
    SaveFile cut = parse_ok(Bytes(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(kTailOffset)));
    CHECK(get_field(cut, "event", 0, "state").error().code == SaveErrorCode::too_short);
    CHECK(get_field(cut, "colony", 0, "owner").has_value());

    // Every failed call left the save as it was.
    CHECK(*serialize_save(s) == *serialize_save(before));
}

TEST_CASE("save writer: a text that does not fit is an error of serialize_save", "[save][fields]") {
    SaveFile s = parse_ok(test::synthetic_save_bytes(6));
    s.players[2].leader = std::string(21, 'x');
    const auto out = serialize_save(s, "t.gam");
    REQUIRE_FALSE(out.has_value());
    CHECK(out.error().code == SaveErrorCode::value_out_of_range);
    CHECK(out.error().offset == kPlayerOffset + 2 * kPlayerSize);
    CHECK(out.error().message.find("player[2].leader") != std::string::npos);
    CHECK(out.error().message.find("21 bytes") != std::string::npos);
    s.players[2].leader = "ok";
    s.ships[9].name = std::string("a\0b", 3);
    const auto nul = serialize_save(s);
    REQUIRE_FALSE(nul.has_value());
    CHECK(nul.error().message.find("ship[9].name") != std::string::npos);
    s.ships[9].name = "fine";
    s.star_count = 73;
    const auto count = serialize_save(s);
    REQUIRE_FALSE(count.has_value());
    CHECK(count.error().code == SaveErrorCode::count_out_of_range);
    CHECK(count.error().message.find("star count is 73") != std::string::npos);
}

TEST_CASE("save writer: only a file the original loads is written as an original save", "[save][fields]") {
    Bytes b = test::synthetic_save_bytes(8);
    SaveFile s = parse_ok(b);
    const auto wrong_version = check_original_layout(s, "v.gam");
    REQUIRE(wrong_version.has_value());
    CHECK(wrong_version->code == SaveErrorCode::not_original_layout);
    CHECK(wrong_version->message.find("0xE0") != std::string::npos);
    s.header.header_u32_0 = kFormatVersion;
    s.header.colony_slot_high_water = 10;
    CHECK_FALSE(check_original_layout(s).has_value());
    CHECK(serialize_original_save(s).has_value());

    s.tail.push_back(0);
    const auto size = check_original_layout(s);
    REQUIRE(size.has_value());
    CHECK(size->message.find("208001") != std::string::npos);
    s.tail.pop_back();
    s.header.colony_slot_high_water = 251;
    CHECK(check_original_layout(s)->code == SaveErrorCode::count_out_of_range);
    s.header.colony_slot_high_water = 10;

    const fs::path dir = test::unique_root("openmoo2-save-writer-test");
    fs::create_directories(dir);
    const auto written = write_original_save_file(dir / "SAVE3.GAM", s);
    REQUIRE(written.has_value());
    CHECK(*written == kStandardSize);
    CHECK(fs::file_size(dir / "SAVE3.GAM") == kStandardSize);
    CHECK_FALSE(fs::exists(dir / "SAVE3.GAM.tmp"));
    CHECK(read_save_file(dir / "SAVE3.GAM").has_value());
    s.header.header_u32_0 = 1;
    CHECK_FALSE(write_original_save_file(dir / "SAVE4.GAM", s).has_value());
    CHECK_FALSE(fs::exists(dir / "SAVE4.GAM"));
}
