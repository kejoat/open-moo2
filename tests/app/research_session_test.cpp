// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The research box through the app (synthetic save, data and the shipped rule tables; no game data): the click on the
// map's research readout pushes the box, errors name what is missing.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "../save/synthetic_save.hpp"
#include "../ui/research_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/research_screen.hpp"

using namespace openmoo2;

namespace {
// Offsets inside the player record (docs/re/research.md section 1).
constexpr std::size_t kFieldStateOffset = 0xC4, kAppStateOffset = 0x117, kResearchTargetOffset = 0x321,
                      kFreeResearchOffset = 0x8B5;

// Options that open a synthetic save with the research box's data.
app::Options research_options(const std::string& name) {
    const auto data = test::make_research_data(name + "-data");
    // the galaxy map's pictures into the same folder
    const auto galaxy = test::make_galaxy_data(name + "-galaxy");
    for (const auto& file : std::filesystem::directory_iterator(galaxy)) {
        const std::filesystem::path target = data / file.path().filename();
        if (!std::filesystem::exists(target)) {
            std::filesystem::copy_file(file.path(), target);
        }
    }
    save::Bytes bytes = test::synthetic_galaxy_save_bytes();
    const std::size_t p = save::kPlayerOffset;
    for (std::size_t i = kFieldStateOffset; i < kFreeResearchOffset + 1; ++i) {
        bytes[p + i] = 0;
    }
    bytes[p + kFieldStateOffset + 29] = 2;  // column 4's start field, with two selectable apps
    bytes[p + kAppStateOffset + 13] = 1;
    bytes[p + kResearchTargetOffset] = 29;
    bytes[p + kResearchTargetOffset + 1] = 13;
    bytes[0x102] = 1;  // the difficulty of the header (the research loader checks it as the economy loader does)
    bytes[0x25B] = 0;  // the colony slot count of the header
    bytes[0x25C] = 0;
    const auto file = data / "SAVE1.GAM";
    test::write_galaxy_file(file, bytes);
    app::Options o;
    o.load = file.string();
    o.data_dir = data.string();
    return o;
}

// A session with the program's rule tables.
app::Session open_session() {
    app::Session session;
    auto rules = content::load_game_rules(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    session.rules = std::make_shared<const content::GameRules>(std::move(*rules));
    return session;
}

}  // namespace

TEST_CASE("app: the research readout of the map opens the research box", "[app][research]") {
    const app::Options o = research_options("openmoo2-research");
    app::Session session = open_session();
    auto map = app::open_galaxy_map(o, session);
    REQUIRE(map);
    {
        auto direct = app::open_research_screen(session);
        INFO(std::string(direct ? "" : direct.error()));
        REQUIRE(direct);
    }
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {575, 380};
    ui::Transition t = (*map)->handle(click);
    REQUIRE(t.kind == ui::Transition::Kind::push);
    REQUIRE(t.next);
    CHECK(t.next->name() == "research-box");
    CHECK_FALSE(t.next->opaque());
    ui::Surface surface;
    t.next->draw(surface);
    CHECK(surface.pixels().at({80, 5}) == 31);  // the box's background
    // Escape closes it; the map is left as it was.
    ui::InputEvent esc;
    esc.type = ui::InputEvent::Type::key_down;
    esc.key = ui::Key::escape;
    CHECK(t.next->handle(esc).kind == ui::Transition::Kind::pop);
}

TEST_CASE("app: the research value of the map follows an order at once", "[app][research][values]") {
    const app::Options o = research_options("openmoo2-research-values");
    app::Session session = open_session();
    auto map = app::open_galaxy_map(o, session);
    REQUIRE(map);
    // A completed field: the flag of the breakthrough is set and there is no target.
    save::SaveFile done = *session.save;
    done.players[0].raw[0x24] = 0;  // still in the game
    done.players[0].raw[0x30] = 1;
    done.players[0].raw[kResearchTargetOffset] = 0;
    done.players[0].raw[kResearchTargetOffset + 1] = 0;
    session.save = std::make_shared<const save::SaveFile>(done);
    const auto& screen = dynamic_cast<const ui::GalaxyMapScreen&>(**map);
    ui::Surface surface;
    (*map)->draw(surface);
    REQUIRE(screen.view().values);
    CHECK(screen.view().values->research_pending);
    CHECK_FALSE(screen.view().values->has_target);

    const sim::CommandResult chosen = app::issue_command(
        session, sim::Command{.player = session.viewer, .order = sim::ChooseResearch{.field = 29, .app = 0}});
    INFO(chosen.message);
    REQUIRE(chosen.ok());
    (*map)->draw(surface);
    REQUIRE(screen.view().values);
    CHECK_FALSE(screen.view().values->research_pending);
    CHECK(screen.view().values->has_target);
}

TEST_CASE("app: the research box without a loaded save or rules is an error", "[app][research]") {
    app::Session empty;
    auto none = app::open_research_screen(empty);
    REQUIRE_FALSE(none);
    CHECK(none.error().find("research screen") != std::string::npos);

    // a damaged target field names the offset and value
    app::Options o = research_options("openmoo2-research-bad");
    app::Session session = open_session();
    auto map = app::open_galaxy_map(o, session);
    REQUIRE(map);
    auto bytes = save::read_save_file(o.load);
    REQUIRE(bytes);
    save::SaveFile damaged = *bytes;
    damaged.players[0].raw[kResearchTargetOffset] = 90;
    session.save = std::make_shared<const save::SaveFile>(damaged);
    auto bad = app::open_research_screen(session);
    REQUIRE_FALSE(bad);
    CHECK(bad.error().find("90") != std::string::npos);
}
