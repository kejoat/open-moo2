// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Every map of a story in the campaign editor has its stars (#2820): also behind the first one, in every ready-made
// story and for a map added by hand, in the session that made it and after it was saved and opened again. Needs
// MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "editor_program.hpp"
#include "openmoo2/editor/story.hpp"
#include "openmoo2/editor/work.hpp"

using namespace openmoo2;
using namespace openmoo2::test;

namespace {

// Opens the editor, for a new campaign or for the one in this folder, and gives its desk.
std::shared_ptr<ui::EditorDesk> open_desk(Program& p, const std::optional<fs::path>& folder = std::nullopt) {
    auto screen = app::open_campaign_editor(p.options, p.session, folder);
    INFO((screen ? std::string{} : screen.error()));
    REQUIRE(screen.has_value());
    auto desk = p.session.editor_desk.lock();
    REQUIRE(desk != nullptr);
    return desk;
}

std::vector<std::string> maps_of(const editor::Work& work) {
    std::vector<std::string> out;
    for (const editor::ChartStation& s : work.chart().stations) {
        if (s.kind == editor::StationKind::map) {
            out.push_back(s.id);
        }
    }
    return out;
}

// The map shows its stars and takes another galaxy, size and people; a goal nobody can reach is a hint of the list.
void check_map(editor::Work& work, const std::string& map) {
    INFO("map " << map);
    REQUIRE(work.show_map(map));
    REQUIRE(work.plan().map == map);
    CHECK(work.galaxy().stars.size() >= 20);
    CHECK(editor::home_of(work.galaxy(), 0) >= 0);
    CHECK(work.galaxy().fingerprint == work.plan().fingerprint);  // the very one the game will make

    const std::uint32_t seed = work.plan().seed;
    editor::Words fault = work.another_galaxy("g", seed + 17);
    INFO(fault.en);
    CHECK(fault.empty());
    CHECK(work.plan().seed == seed + 17);
    CHECK_FALSE(work.galaxy().stars.empty());

    editor::Plan to = work.plan();
    to.size = to.size == 1 ? 0 : 1;
    fault = work.change("s", to);
    CHECK(fault.empty());
    CHECK(work.plan().size == to.size);
    to = work.plan();
    REQUIRE_FALSE(to.rivals.empty());
    // A people nobody has on this map.
    int race = 0;
    while (race == to.race || std::ranges::find(to.rivals, race, &editor::Rival::race) != to.rivals.end()) {
        ++race;
    }
    to.rivals.front().race = race;
    fault = work.change("r", to);
    CHECK(fault.empty());
    CHECK(work.plan().rivals.front().race == race);
    CHECK(editor::home_of(work.galaxy(), 1) >= 0);

    const auto hold = editor::new_task(editor::Card::hold, work.plan(), work.galaxy(), false);
    REQUIRE(hold.has_value());
    to = work.plan();
    to.tasks = {editor::with_number(*hold, editor::FieldKind::count, editor::kMostSystems)};
    REQUIRE(work.change("t", to).empty());
    while (work.look_at_next_map()) {  // what the program does while nobody does anything
    }
    const auto& points = work.points();
    CHECK(std::ranges::any_of(points, [&](const editor::Point& p) { return p.station == map && !p.task.empty(); }));
}

}  // namespace

TEST_CASE("campaign editor: every map of every ready story has its stars, also when it is opened again (#2820)",
          "[app][editor][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = unique_root("campaign-editor-maps");
    int number = 0;
    for (const Language language : {Language::english, Language::german}) {
        for (std::size_t story = 0; story < editor::kStories; ++story) {
            INFO("story " << story);
            const fs::path campaigns = root / std::to_string(++number);
            fs::create_directories(campaigns);
            Program p(dir, campaigns, save::SidecarMode::modern, language);
            fs::path folder;
            std::vector<std::string> maps;
            {
                const auto desk = open_desk(p);
                editor::Work& work = *desk->work;
                const auto did = work.tell_story("story", static_cast<editor::Story>(story));
                INFO(did.fault.en);
                REQUIRE(did.fault.empty());
                // One more by hand, behind the first map.
                const auto more = work.add_station("map", editor::StationKind::map, work.plan().map);
                INFO(more.fault.en);
                REQUIRE(more.fault.empty());
                maps = maps_of(work);
                REQUIRE(maps.size() >= 2);
                check_map(work, more.station);  // in the session that made it
                REQUIRE(work.save_now());
                folder = work.folder();
            }
            const auto desk = open_desk(p, folder);
            CHECK(maps_of(*desk->work) == maps);
            for (const std::string& map : maps) {
                check_map(*desk->work, map);
            }
        }
    }
}
