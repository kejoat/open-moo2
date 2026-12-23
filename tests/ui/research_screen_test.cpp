// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The research box with synthetic data (research_fixture.hpp): loader texts, layer positions, colours of the target
// and hover sets, the hover bracket, input. Data-gated comparison with captures: research_screen_data_test.cpp.
#include "openmoo2/ui/research_screen.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "research_fixture.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint8_t kBlank = 0xFE;

// A research slot with made-up lines.
sim::ResearchSlot slot_of(std::uint8_t field, std::vector<sim::ResearchLine> lines, std::int32_t remaining = 80) {
    sim::ResearchSlot s;
    s.present = true;
    s.column = 1;
    s.field = field;
    s.remaining = remaining;
    s.lines = std::move(lines);
    return s;
}

// The box on the synthetic data folder.
struct Box {
    content::DataFiles files;
    ui::Assets assets;
    sim::ResearchBoxView view;
    std::shared_ptr<const ui::ResearchBoxArt> art;
    explicit Box(const std::string& name) : files(test::make_research_data(name)), assets(files) {}
    void load() {
        auto a = ui::load_research_box_art(assets, view);
        REQUIRE(a);
        art = *a;
    }
};

// The colour index at a canvas point.
std::uint8_t at(ui::Surface& s, std::int32_t x, std::int32_t y) {
    return s.pixels().at({x, y});
}

}  // namespace

TEST_CASE("research box: texts come from the data's tech names, messages and E strings", "[ui][research]") {
    Box box("research-art");
    box.view.slots[0] = slot_of(29, {{13, false, true}, {66, false, false}}, 80);
    box.view.slots[1] = slot_of(31, {{0, true, false}}, 250);
    sim::ResearchSlot repeat = slot_of(75, {{75 + 0x81, false, false}}, 25000);
    repeat.repeatable = true;
    repeat.repeat_number = 3;
    box.view.slots[2] = repeat;
    box.load();
    const ui::ResearchBoxArt& art = *box.art;
    CHECK(art.slots[0].present);
    CHECK(art.slots[0].title == "F29");
    CHECK(art.slots[0].cost == "80 RP");
    REQUIRE(art.slots[0].lines.size() == 2);
    CHECK(art.slots[0].lines[0].text == "A13");  // string 83 + 13
    CHECK(art.slots[0].lines[0].bright);
    CHECK(art.slots[0].lines[1].text == "A66");
    CHECK(art.slots[1].lines[0].text == "PLACEHOLDER");  // BILLTEXT entry 6 * 62 + language 0
    CHECK(art.slots[2].title == "HYPER");                // E string 644
    CHECK(art.slots[2].lines[0].text == "A204 III");     // app name, a space, the Roman numeral of the counter
    CHECK(art.slots[2].cost == "25000 RP");
    CHECK_FALSE(art.slots[3].present);
    CHECK(ui::research_roman_numeral(1) == "I");
    CHECK(ui::research_roman_numeral(20) == "XX");
    CHECK(ui::research_roman_numeral(0).empty());
    CHECK(ui::research_roman_numeral(21).empty());
    CHECK(ui::research_unit_text(0) == "RP");
    CHECK(ui::research_unit_text(1) == "FP");
    CHECK(ui::research_unit_text(4) == "PP");
}

TEST_CASE("research box: a missing picture or text is an error naming it", "[ui][research]") {
    Box box("research-missing");
    box.view.slots[0] = slot_of(29, {{13, false, false}});
    std::filesystem::remove(box.files.dir() / "TECHNAME.LBX");
    content::DataFiles files(box.files.dir());
    ui::Assets assets(files);
    auto a = ui::load_research_box_art(assets, box.view);
    REQUIRE_FALSE(a);
    CHECK(a.error().find("TECHNAME") != std::string::npos);
}

TEST_CASE("research box: layers at the original's places, palette part first", "[ui][research]") {
    Box box("research-draw");
    box.view.slots[0] = slot_of(29, {{13, false, true}, {66, false, false}});
    box.load();
    ui::ResearchBoxArt art = *box.art;
    art.slots[0].title = "A";
    art.slots[0].cost = "AB";
    art.slots[0].target = true;
    art.slots[0].lines[0].text = "B";
    art.slots[0].lines[1].text = "A";
    ui::Surface surface;
    surface.pixels().fill(kBlank);
    ui::draw_research_box(surface, art, {});
    // palette part of the background: colours 224, 225
    CHECK(surface.palette()[224].r == 1);
    CHECK(surface.palette()[225].b == 6);
    // background: its pixel (0, 5) at (80, 0) + (0, 5); headers at (x + 6, y); cancel at (269, 452)
    CHECK(at(surface, 80, 5) == 31);
    // black under it, but not under its corners
    CHECK(at(surface, 551, 472) == 0);
    CHECK(at(surface, 551, 4) == 0);
    CHECK(at(surface, 551, 3) == kBlank);
    CHECK(at(surface, 551, 473) == kBlank);
    CHECK(at(surface, 552, 100) == kBlank);
    for (std::size_t k = 0; k < 8; ++k) {
        const render::Point o = ui::kResearchSlotOrigin[k];
        CHECK(at(surface, o.x + 6, o.y) == 40 + k);
        CHECK(at(surface, o.x + 15, o.y + 2) == 40 + k);
        CHECK(at(surface, o.x + 16, o.y) == 0);
    }
    CHECK(at(surface, 269, 452) == 60);
    CHECK(at(surface, 278, 455) == 60);
    // title (font 4) at (x, y + 21) in the target colours: glyph A = slot 0 at (0,0), slot 1 at (2,0), slot 0 at (2,1)
    CHECK(at(surface, 95, 51) == ui::kResearchTarget[0]);
    CHECK(at(surface, 97, 51) == ui::kResearchTarget[1]);
    CHECK(at(surface, 97, 52) == ui::kResearchTarget[0]);
    // cost "AB" right aligned: width 7, so it starts at x + 212 - 6 = 301, y + 2; glyph B = slot 2 at (0, 0) after A
    CHECK(at(surface, 301, 32) == ui::kResearchTarget[0]);
    CHECK(at(surface, 305, 32) == ui::kResearchTarget[2]);
    // line 0 (bright: target set) at (x + 10, y + 40): B = slot 2; line 1 (normal set) at y + 55: A
    CHECK(at(surface, 105, 70) == ui::kResearchTarget[2]);
    CHECK(at(surface, 105, 85) == ui::kResearchNormal[0]);
    CHECK(at(surface, 107, 85) == ui::kResearchNormal[1]);
    // a slot that is not present draws its header only
    CHECK(at(surface, 322 + 6, 31) == 41);
    CHECK(at(surface, 322, 31 + 21) == 0);
}

TEST_CASE("research box: the hovered slot gets hover colours, the outline and the bracket of the current line",
          "[ui][research]") {
    Box box("research-hover");
    box.view.slots[0] = slot_of(29, {{13, false, true}, {66, false, false}});
    box.load();
    ui::ResearchBoxArt art = *box.art;
    art.slots[0].title = "A";
    art.slots[0].cost = "A";
    art.slots[0].target = true;
    art.slots[0].lines[0].text = "B";
    art.slots[0].lines[1].text = "B";
    ui::ResearchBoxState state;
    state.slot = 0;
    state.line[0] = 1;
    state.frame = 12;
    ui::Surface surface;
    surface.pixels().fill(kBlank);
    ui::draw_research_box(surface, art, state);
    // title and cost in the hover set (glyph A slot 1 at +2), the current line in the hover set, line 0 stays target
    CHECK(at(surface, 97, 51) == ui::kResearchHover[1]);
    CHECK(at(surface, 304, 32) == ui::kResearchHover[0]);
    CHECK(at(surface, 105 + 0, 85) == ui::kResearchHover[2]);
    CHECK(at(surface, 105, 70) == ui::kResearchTarget[2]);
    // outline (x - 2, y + 18) .. (x + 215, y + 99); bracket for line 1: row 30 + 45 + 15 = 90
    const std::uint8_t c = ui::kResearchHighlightColour;
    CHECK(at(surface, 93, 48) == c);
    CHECK(at(surface, 310, 48) == c);
    CHECK(at(surface, 93, 129) == c);
    CHECK(at(surface, 310, 129) == c);
    CHECK(at(surface, 200, 48) == c);
    CHECK(at(surface, 93, 100) == c);
    CHECK(at(surface, 92, 48) != c);
    CHECK(at(surface, 200, 47) != c);
    CHECK(at(surface, 96, 67) == c);  // the vertical line starts at y + 37
    CHECK(at(surface, 96, 89) == c);
    CHECK(at(surface, 96, 66) != c);
    for (std::int32_t x = 96; x <= 103; ++x) {
        CHECK(at(surface, x, 90) == c);
    }
    CHECK(at(surface, 102, 89) == c);
    CHECK(at(surface, 102, 91) == c);
    CHECK(at(surface, 101, 88) == c);
    CHECK(at(surface, 100, 93) == c);
    CHECK(at(surface, 96, 75) == c);   // the vertical line also passes line 0's row ...
    CHECK(at(surface, 102, 74) != c);  // ... but line 0 has no arrow head
    // the highlight colour pulses
    CHECK(surface.palette()[c] == ui::research_pulse(12));
    // a hovered slot that gives every app: brackets on both lines
    art.slots[0].all_lines = true;
    ui::Surface all;
    all.pixels().fill(kBlank);
    ui::draw_research_box(all, art, state);
    CHECK(at(all, 103, 75) == c);
    CHECK(at(all, 103, 90) == c);
}

TEST_CASE("research box: the pulse stays between the observed colours", "[ui][research]") {
    const formats::Vga6 lo = ui::research_pulse(0);
    CHECK(lo.r == 9);
    CHECK(lo.g == 32);
    CHECK(lo.b == 0);
    const formats::Vga6 hi = ui::research_pulse(27);  // the fifth step of 6.6 ticks
    CHECK(hi.r == 39);
    CHECK(hi.g == 62);
    CHECK(hi.b == 7);
    for (std::uint32_t f = 0; f < 200; ++f) {
        const formats::Vga6 c = ui::research_pulse(f);
        CHECK(c.r >= 9);
        CHECK(c.r <= 39);
        CHECK(c.g >= 32);
        CHECK(c.g <= 62);
        CHECK(c.b <= 7);
    }
    CHECK(ui::research_pulse(6) == lo);
    CHECK(ui::research_pulse(7).r == 17);
    CHECK(ui::research_pulse(53) == lo);  // eight steps later
}

TEST_CASE("research box: input - hover, pick, cancel, escape", "[ui][research]") {
    Box box("research-input");
    box.view.slots[0] = slot_of(29, {{13, false, true}, {66, false, false}});
    box.view.slots[3] = slot_of(31, {{70, false, false}});
    box.load();
    ui::ResearchBoxScreen screen(box.art, box.view);
    CHECK_FALSE(screen.opaque());
    const auto move = [&](std::int32_t x, std::int32_t y) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_move;
        e.pos = {x, y};
        return screen.handle(e);
    };
    const auto click = [&](std::int32_t x, std::int32_t y) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_down;
        e.button = ui::MouseButton::left;
        e.pos = {x, y};
        return screen.handle(e);
    };
    const auto up = [&](std::int32_t x, std::int32_t y) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_up;
        e.pos = {x, y};
        return screen.handle(e);
    };
    CHECK(move(200, 60).kind == ui::Transition::Kind::stay);
    REQUIRE(screen.state().slot);
    CHECK(*screen.state().slot == 0);
    CHECK(screen.state().line[0] == 0);
    move(200, 84);  // the first line and the title: rows 51..84
    CHECK(screen.state().line[0] == 0);
    move(200, 85);
    CHECK(screen.state().line[0] == 1);
    move(200, 60);
    move(200, 125);  // inside the slot box but below the lines: the last line
    CHECK(*screen.state().slot == 0);
    CHECK(screen.state().line[0] == 1);
    move(200, 40);  // the header strip is outside the box
    CHECK_FALSE(screen.state().slot);
    move(400, 140);  // slot 3 (x 322, y 135): box starts at y 153
    CHECK_FALSE(screen.state().slot);
    move(400, 160);
    REQUIRE(screen.state().slot);
    CHECK(*screen.state().slot == 3);
    move(150, 300);  // slot 4 has no field: no hover
    CHECK_FALSE(screen.state().slot);
    // without a pick handler a click on a line changes nothing
    CHECK(click(200, 76).kind == ui::Transition::Kind::stay);
    CHECK(up(200, 76).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().slot);
    // with one the line under the pointer is picked when the button is let go; the slot blinks (plain, highlighted
    // without brackets, plain) while the pulse stands still, then the handler gets field and app
    std::uint8_t field = 0;
    std::uint16_t app = 0;
    screen.set_pick_handler([&](std::uint8_t f, std::uint16_t a) {
        field = f;
        app = a;
        return ui::Transition::pop();
    });
    CHECK(click(400, 160).kind == ui::Transition::Kind::stay);
    const std::uint32_t pressed_frame = screen.state().frame;
    for (int t = 0; t < 10; ++t) {
        (void)screen.tick();
    }
    CHECK(screen.state().slot == std::optional<std::size_t>{3});
    CHECK(screen.state().marks);
    CHECK(screen.state().frame == pressed_frame + 5);  // half the speed while the button is down
    move(200, 92);
    CHECK(up(200, 92).kind == ui::Transition::Kind::stay);
    CHECK_FALSE(screen.state().slot);
    CHECK_FALSE(screen.state().marks);
    int ticks = 0;
    int lit = 0;
    ui::Transition done;
    while (done.kind == ui::Transition::Kind::stay && ++ticks < 100) {
        CHECK(field == 0);
        done = screen.tick();
        lit += screen.state().slot ? 1 : 0;
    }
    CHECK(done.kind == ui::Transition::Kind::pop);
    CHECK(ticks == 39);
    CHECK(screen.state().frame == pressed_frame + 5);
    CHECK(lit == 13);
    CHECK(field == 29);
    CHECK(app == 66);
    // the cancel button closes the box when it is let go over it, escape at once; other clicks do nothing
    CHECK(click(300, 460).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().cancel_pressed);
    CHECK(up(300, 440).kind == ui::Transition::Kind::stay);
    CHECK_FALSE(screen.state().cancel_pressed);
    (void)click(300, 460);
    CHECK(up(300, 460).kind == ui::Transition::Kind::pop);
    CHECK(click(300, 440).kind == ui::Transition::Kind::stay);
    CHECK(up(300, 440).kind == ui::Transition::Kind::stay);
    ui::InputEvent esc;
    esc.type = ui::InputEvent::Type::key_down;
    esc.key = ui::Key::escape;
    CHECK(screen.handle(esc).kind == ui::Transition::Kind::pop);
    // the screen clock drives the pulse
    const std::uint32_t before = screen.state().frame;
    (void)screen.tick();
    CHECK(screen.state().frame == before + 1);
}

TEST_CASE("galaxy map: a click on the research readout calls the research handler", "[ui][research]") {
    ui::GalaxyMapScreen map(sim::GalaxyView{}, ui::MapViewport::whole_galaxy(15, 1), nullptr);
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    e.pos = {575, 380};
    CHECK(map.handle(e).kind == ui::Transition::Kind::stay);  // no handler yet
    int calls = 0;
    map.set_research_handler([&] {
        ++calls;
        return ui::Transition::pop();
    });
    CHECK(map.handle(e).kind == ui::Transition::Kind::pop);
    CHECK(calls == 1);
    e.pos = {544, 380};  // left of the readout
    CHECK(map.handle(e).kind == ui::Transition::Kind::stay);
    CHECK(calls == 1);
}

TEST_CASE("research advisor: the same box over the scientist, 81 pixels further right, and no way out but a pick",
          "[ui][research]") {
    Box box("research-advisor");
    box.view.slots[0] = slot_of(29, {{13, false, false}, {66, false, false}});
    box.load();
    auto art = std::make_shared<ui::ResearchBoxArt>(*box.art);
    auto scientist = std::make_shared<ui::ResearchAdvisorArt>();
    scientist->scientist.fill(77);
    art->advisor = scientist;
    art->cancel = {};
    ui::ResearchBoxScreen screen(art, box.view);
    CHECK(screen.name() == "research-advisor");
    CHECK(screen.opaque());
    ui::Surface surface;
    surface.pixels().fill(kBlank);
    screen.draw(surface);
    CHECK(at(surface, 20, 200) == 77);  // the scientist
    CHECK(at(surface, 80 + ui::kResearchAdvisorDx, 5) == 31);
    const render::Point o{ui::kResearchSlotOrigin[7].x + ui::kResearchAdvisorDx, ui::kResearchSlotOrigin[7].y};
    CHECK(at(surface, o.x + 6, o.y) == 47);

    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::escape;
    CHECK(screen.handle(e).kind == ui::Transition::Kind::stay);
    e = {};
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    e.pos = {ui::kResearchCancelRect.x + 5, ui::kResearchCancelRect.y + 5};
    CHECK(screen.handle(e).kind == ui::Transition::Kind::stay);
    int picked = -1;
    screen.set_pick_handler([&](std::uint8_t, std::uint16_t app) {
        picked = app;
        return ui::Transition::pop();
    });
    const render::Point slot{ui::kResearchSlotOrigin[0].x + ui::kResearchAdvisorDx, ui::kResearchSlotOrigin[0].y};
    e.pos = {slot.x + 15, slot.y + 60};  // the second line
    (void)screen.handle(e);
    e.type = ui::InputEvent::Type::mouse_up;
    (void)screen.handle(e);
    ui::Transition done = ui::Transition::stay();
    for (int i = 0; i < 60 && done.kind == ui::Transition::Kind::stay; ++i) {
        done = screen.tick();  // the slot blinks before the box closes
    }
    CHECK(done.kind == ui::Transition::Kind::pop);
    CHECK(picked == 66);
}
