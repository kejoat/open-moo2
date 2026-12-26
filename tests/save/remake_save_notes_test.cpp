// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The notes on the map in the Remake save (#304, section `note`): written and read back, absent without notes.
#include <catch2/catch_test_macros.hpp>

#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;

namespace {

// A Remake save with the given notes.
RemakeSave game(std::vector<std::string> notes) {
    auto parsed = parse_save(test::synthetic_galaxy_save_bytes(3), "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = kFormatVersion;
    for (Colony& c : parsed->colonies) {
        c.owner = kColonyFreeOwner;
        c.raw[0] = kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    parsed->header.description = "Synthetic, test";
    Sidecar settings;
    settings.mode = SidecarMode::modern;
    settings.remake_version = "0.4.2";
    settings.rules_hash = std::string(64, 'a');
    settings.map_notes = std::move(notes);
    auto r = from_original_save(*parsed, settings, kOriginNewGame, "", "s.gam");
    REQUIRE(r.has_value());
    return *r;
}

}  // namespace

TEST_CASE("remake save: the notes on the map are kept", "[save][notes]") {
    const std::vector<std::string> lines{"@0", "3 attack Grüße", "@1", "4 own"};
    const RemakeSave save = game(lines);
    const auto bytes = serialize_remake_save(save, "n.omsave");
    INFO((bytes ? std::string{} : bytes.error().message));
    REQUIRE(bytes.has_value());
    const auto read = parse_remake_save(*bytes, "n.omsave");
    REQUIRE(read.has_value());
    CHECK(read->map_notes == lines);
    CHECK(read->unknown_sections.empty());
    CHECK(remake_settings_sidecar(*read).map_notes == lines);

    const auto none = serialize_remake_save(game({}), "n.omsave");
    REQUIRE(none.has_value());
    CHECK(none->size() < bytes->size());
    CHECK(parse_remake_save(*none, "n.omsave")->map_notes.empty());
}

// A bad line does not cost the save (#1264): a note keeps what is text. A bad mark of an empire takes its notes along:
// they would go to the empire before.
TEST_CASE("remake save: a note that is not text is mended, the game is saved", "[save][notes]") {
    using Lines = std::vector<std::string>;
    const auto kept = [](const Lines& lines) {
        const auto bytes = serialize_remake_save(game(lines), "n.omsave");
        INFO((bytes ? std::string{} : bytes.error().message));
        REQUIRE(bytes.has_value());
        const auto read = parse_remake_save(*bytes, "n.omsave");
        INFO((read ? std::string{} : read.error().message));
        REQUIRE(read.has_value());
        return read->map_notes;
    };
    CHECK(kept({"@0", "3 attack a\x01", "4 own", "", "5 own \xFF", "@1", "6 own " + std::string(1100, 'x'), "7 own"}) ==
          Lines{"@0", "3 attack a?", "4 own", "5 own ?", "@1", "6 own " + std::string(1018, 'x'), "7 own"});
    CHECK(kept({"@0", "3 attack", "@1\x02", "4 own", "5 own", "@2", "6 own"}) ==
          Lines{"@0", "3 attack", "@2", "6 own"});
    CHECK(kept({std::string("a\x01", 2)}) == Lines{"a?"});
}
