// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Find by name (#298) and the notes on the map (#304) in a running game: only what the player knows is found, the notes
// live in the Remake save, Classic has neither. Synthetic data.
#include "openmoo2/app/find_notes.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "../save/synthetic_save.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/app/comforts.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// A running program on the synthetic galaxy save, in the given mode.
struct Game {
    app::Options options;
    app::Session session;
};

void setup(Game& g, const std::string& name, save::SidecarMode mode) {
    const auto data = test::make_galaxy_data(name + "-data");
    save::Bytes bytes = test::loadable_galaxy_save_bytes();
    bytes[0x102] = 1;  // a difficulty there is, or the list of the leaders refuses the save
    auto parsed = save::parse_save(bytes, "s.gam");
    REQUIRE(parsed.has_value());
    parsed->header.header_u32_0 = save::kFormatVersion;
    for (save::Colony& c : parsed->colonies) {
        c.owner = save::kColonyFreeOwner;
        c.raw[0] = save::kColonyFreeOwner;
    }
    parsed->header.colony_slot_high_water = 10;
    parsed->stars[0].name = "M\xFCll";  // Latin-1, as the map draws it
    // Nobody has explored the stars of the second half, and no empire sees everything.
    for (std::size_t i = parsed->stars.size() / 2; i < parsed->stars.size(); ++i) {
        parsed->stars[i].raw[save::kStarExploredOffset] = 0;
    }
    for (save::Player& p : parsed->players) {
        p.raw[save::kPlayerAllSeeingOffset] = 0;
        p.raw[save::kPlayerGalacticLoreOffset] = 0;
    }
    const fs::path file = data / "SAVE1.GAM";
    REQUIRE(save::write_original_save_file(file, *parsed).has_value());
    fs::remove_all(data / "saves");
    fs::create_directories(data / "saves");
    g.options.load = file.string();
    g.options.data_dir = data.string();
    g.options.auto_save_dir = (data / "saves").string();
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    g.session.rules = std::make_shared<content::GameRules>(std::move(*rules));
    g.session.game_mode = mode;
    g.session.program_mode = mode;
    g.session.comforts = mode == save::SidecarMode::classic ? ComfortFeatures::none() : ComfortFeatures{};
    REQUIRE(app::open_galaxy_map(g.options, g.session));
}

}  // namespace

TEST_CASE("app: the find window holds the stars whose names the player knows, no others", "[app][find]") {
    Game g;
    setup(g, "openmoo2-find", save::SidecarMode::modern);
    const auto view = app::session_galaxy_view(g.session);
    REQUIRE(view);
    std::vector<std::int32_t> known;
    for (std::size_t i = 0; i < view->stars.size(); ++i) {
        if (view->stars[i].explored || view->stars[i].name_tone != sim::NameTone::hidden) {
            known.push_back(static_cast<std::int32_t>(i));
        }
    }
    std::vector<std::int32_t> found;
    for (const ui::FindEntry& e : app::find_entries(g.session)) {
        if (e.kind == ui::FindKind::star) {
            found.push_back(e.number);
            CHECK(e.name == render::font_text_to_utf8(view->stars[static_cast<std::size_t>(e.number)].name,
                                                      openmoo2::DataLanguage::english));
        }
        CHECK(app::event_place_known(g.session, *view, {.place = e.place, .number = e.number}));
    }
    CHECK(found == known);
    CHECK(known.size() < view->stars.size());  // unexplored stars without a known name are left out
}

TEST_CASE("app: a click on the line of a lost colony opens its star, not the colony with its number (#1144)",
          "[app][find][log]") {
    constexpr std::uint16_t kColony = 5, kPlanet = 3, kOther = 4;
    Game g;
    setup(g, "openmoo2-log-jump", save::SidecarMode::modern);
    auto screen = app::open_galaxy_map(g.options, g.session);
    REQUIRE(screen);
    auto* map = dynamic_cast<ui::GalaxyMapScreen*>(screen->get());
    REQUIRE(map != nullptr);
    std::vector<std::size_t> opened;
    map->set_star_handler([&opened](std::size_t star, render::Point) {
        opened.push_back(star);
        return ui::Transition::stay();
    });
    // The number is his colony on another planet now; the planet of the line lies at star 0, which he knows.
    auto next = std::make_shared<save::SaveFile>(*g.session.save);
    next->planets[kPlanet].star = 0;
    next->planets[kPlanet].colony = 0xFFFF;
    next->planets[kOther].star = 1;
    next->planets[kOther].colony = kColony;
    next->colonies[kColony].owner = static_cast<std::uint8_t>(g.session.viewer);
    next->colonies[kColony].raw[0] = next->colonies[kColony].owner;
    next->colonies[kColony].planet = kOther;
    g.session.save = std::move(next);
    const auto view = app::session_galaxy_view(g.session);
    REQUIRE(view);
    REQUIRE(app::event_place_known(g.session, *view, {.place = EventPlace::star, .number = 0}));
    const ui::Transition to = app::jump_to_place(
        g.session, *map, {.place = EventPlace::colony, .number = kColony, .text = "old", .anchor = kPlanet});
    CHECK(to.kind == ui::Transition::Kind::stay);
    CHECK(opened == std::vector<std::size_t>{0});
}

TEST_CASE("app: a name with an umlaut is shown and found", "[app][find][notes]") {
    Game g;
    setup(g, "openmoo2-find-umlaut", save::SidecarMode::modern);
    const std::vector<ui::FindEntry> entries = app::find_entries(g.session);
    for (const std::string_view typed : {"mull", "muell", "Müll"}) {
        const std::vector<std::size_t> found = ui::find_matches(entries, typed);
        REQUIRE_FALSE(found.empty());
        CHECK(entries[found.front()].name == "Müll");
        CHECK(entries[found.front()].place == EventPlace::star);
    }
}

TEST_CASE("app: the notes are kept in the Remake save, one set per empire", "[app][notes]") {
    Game g;
    setup(g, "openmoo2-notes", save::SidecarMode::modern);
    MapNotes* notes = app::own_notes(g.session);
    REQUIRE(notes != nullptr);
    notes->set({.star = 1, .sign = NoteSign::defend, .text = "Grüße"});
    g.session.notes[(g.session.viewer + 1U) % g.session.notes.size()].set({.star = 0, .text = "other"});
    CHECK(app::own_notes(g.session)->at(0) == nullptr);  // another empire's note is not mine

    const fs::path path = fs::path(g.options.auto_save_dir) / "N.omsave";
    REQUIRE(app::write_quick_save(g.session, path).empty());
    const auto written = g.session.notes;
    g.session.notes = {};
    REQUIRE(app::load_into_session(g.options, g.session, path).has_value());
    CHECK(g.session.notes == written);
    g.session.forget_game();
    CHECK(app::note_lines(g.session).empty());
}

TEST_CASE("app: Classic has no notes and writes none", "[app][notes]") {
    Game g;
    setup(g, "openmoo2-notes-classic", save::SidecarMode::classic);
    CHECK(app::own_notes(g.session) == nullptr);
    const fs::path path = fs::path(g.options.auto_save_dir) / "N.GAM";
    REQUIRE(app::write_quick_save(g.session, path).empty());
    const auto read = save::load_save_with_sidecar(path);
    REQUIRE(read.has_value());
    CHECK((!read->sidecar || read->sidecar->map_notes.empty()));
}

TEST_CASE(
    "app: an officer whose ship is in a refit leads to the leaders screen, not to a fleet that is not there (#1354)",
    "[app][find]") {
    constexpr std::size_t kShip = 4, kStar = 2, kRecord = 3, kRecordSize = 0x3B;
    Game g;
    setup(g, "openmoo2-find-refit", save::SidecarMode::modern);
    for (const int mode : {0, 4}) {  // in orbit, in the dock
        CAPTURE(mode);
        auto next = std::make_shared<save::SaveFile>(*g.session.save);
        next->ships[kShip].owner = static_cast<std::uint8_t>(g.session.viewer);
        next->ships[kShip].mode = static_cast<std::uint8_t>(mode);
        next->ships[kShip].star_or_trip = kStar;
        next->ships[kShip].raw[0x64] = static_cast<std::uint8_t>(mode);  // the leaders list reads the record
        next->ships[kShip].raw[0x65] = kStar;
        next->ships[kShip].raw[0x66] = 0;
        next->stars[kStar].name = "Dock";
        const std::size_t first = save::kLeaderOffset - save::kStarGapOffset;
        for (std::size_t r = 0; r < 67; ++r) {
            next->star_gap[first + r * kRecordSize + 0x3A] = 0xFF;  // nobody's
        }
        const std::size_t at = first + kRecord * kRecordSize;
        next->star_gap[at + 0] = 'Z';
        next->star_gap[at + 1] = 0;
        next->star_gap[at + 0x23] = 0;  // a ship officer
        next->star_gap[at + 0x35] = kShip;
        next->star_gap[at + 0x36] = 0;
        next->star_gap[at + 0x39] = 1;  // at work
        next->star_gap[at + 0x3A] = static_cast<std::uint8_t>(g.session.viewer);
        g.session.save = std::move(next);
        const auto entries = app::find_entries(g.session);
        const auto officer = std::ranges::find(entries, ui::FindKind::leader, &ui::FindEntry::kind);
        REQUIRE(officer != entries.end());
        CHECK(officer->name == "Z");
        CHECK(officer->place == (mode == 4 ? EventPlace::none : EventPlace::fleet));
        CHECK((officer->detail.find("refit at ") != std::string::npos) == (mode == 4));
    }
}
