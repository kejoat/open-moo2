// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The scripts of mods in the Remake save (#2801, sections `MDEF` and `MSCR`): written and read back; a save without
// them is, byte for byte, the one that the program wrote before it knew them.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>

#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "synthetic_save.hpp"

using namespace openmoo2;
using namespace openmoo2::save;

namespace {

// A made-up game with something in many sections. The version and the switches of the program change with every build,
// so the save gets fixed ones.
RemakeSave game() {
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
    settings.rules_hash = std::string(64, 'a');
    settings.campaign_run = {"campaign test.small 1.0.0 ab", "seed 7", "level hard", "station first 2"};
    settings.campaign_map = {"goal open 1 3", "variable -4"};
    settings.campaign_files = {1, 0, 0, 0, 255};
    settings.journal = {"35010 tax 1 30"};
    settings.scouts = {"1 9 77"};
    auto r = from_original_save(*parsed, settings, kOriginNewGame, "", "s.gam");
    REQUIRE(r.has_value());
    r->meta.remake_version = "0.4.2";
    r->meta.options = {"fix.made_up"};
    return *r;
}

bool has_tag(const Bytes& bytes, std::string_view tag) {
    return std::ranges::search(bytes, tag, [](std::uint8_t a, char b) {
               return a == static_cast<std::uint8_t>(b);
           }).begin() != bytes.end();
}

}  // namespace

TEST_CASE("remake save: without scripts of mods it is what the program wrote before it knew them", "[save][mods]") {
    const auto bytes = serialize_remake_save(game(), "n.omsave");
    REQUIRE(bytes.has_value());
    CHECK_FALSE(has_tag(*bytes, "MDEF"));
    CHECK_FALSE(has_tag(*bytes, "MSCR"));
    // Measured with the program of 729b9f4f6e, before #2801. Another number is right only when the format of every
    // save has changed on purpose.
    CHECK(save_digest(*bytes) == "80543957a3ad00dedbd61dbc4d807c570b23d3431de5e6318634165ee6cf7860");
}

TEST_CASE("remake save: the scripts of mods are kept", "[save][mods]") {
    RemakeSave save = game();
    save.mod_files = {'P', 'K', 0, 255};
    save.mod_scripts = {"script ab 1 runs 3 22000 0 1", "value debt_1 4"};
    const auto bytes = serialize_remake_save(save, "m.omsave");
    INFO((bytes ? std::string{} : bytes.error().message));
    REQUIRE(bytes.has_value());
    const auto read = parse_remake_save(*bytes, "m.omsave");
    REQUIRE(read.has_value());
    CHECK(read->mod_files == save.mod_files);
    CHECK(read->mod_scripts == save.mod_scripts);
    CHECK(read->unknown_sections.empty());
    CHECK(serialize_remake_save(*read, "m.omsave").value() == *bytes);
    const Sidecar settings = remake_settings_sidecar(*read);
    CHECK(settings.mod_files == save.mod_files);
    CHECK(settings.mod_scripts == save.mod_scripts);
    // A large first letter: a program that does not know the parts refuses the save.
    CHECK(has_tag(*bytes, "MDEF"));
    CHECK(has_tag(*bytes, "MSCR"));

    RemakeSave bad = save;
    bad.mod_files.assign(kRemakeMaxCampaign + 1, 0);
    CHECK_FALSE(serialize_remake_save(bad, "m.omsave").has_value());
    bad = save;
    bad.mod_scripts = {"value\n"};
    CHECK_FALSE(serialize_remake_save(bad, "m.omsave").has_value());
}
