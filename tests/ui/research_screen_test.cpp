// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The research box with synthetic data (research_fixture.hpp): loader texts, layer positions, colours of the target
// and hover sets, the hover bracket, input. Data-gated comparison with captures: research_screen_data_test.cpp.
#include "openmoo2/ui/research_screen.hpp"

#include <catch2/catch_test_macros.hpp>

#include "click_parts.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"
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

TEST_CASE("research box: a technology has the own name of a mod (#2490)", "[ui][research][names]") {
    Box box("research-names");
    box.view.slots[0] = slot_of(29, {{13, false, true}, {66, false, false}}, 80);
    box.assets.set_own_names({.things = {{83 + 13, "Our Thing"}}, .races = {}});
    box.load();
    CHECK(box.art->slots[0].title == "F29");
    REQUIRE(box.art->slots[0].lines.size() == 2);
    CHECK(box.art->slots[0].lines[0].text == "Our Thing");
    CHECK(box.art->slots[0].lines[1].text == "A66");
}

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
    CHECK(ui::research_unit_text(4) == "PR");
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

namespace {

// The research window in a stack, played with keys alone (#1412).
struct KeyPlay {
    ui::ScreenStack stack;
    ui::ResearchBoxScreen* screen = nullptr;
    int field = -1;
    int app = -1;
    KeyPlay(std::shared_ptr<const ui::ResearchBoxArt> art, const sim::ResearchBoxView& view, bool classic = false) {
        stack.set_original_keys([classic] { return classic; });
        auto made = std::make_unique<ui::ResearchBoxScreen>(std::move(art), view);
        screen = made.get();
        made->set_pick_handler([this](std::uint8_t f, std::uint16_t a) {
            field = f;
            app = a;
            return ui::Transition::pop();
        });
        stack.push(std::move(made));
    }
    void press(std::initializer_list<ui::Key> keys) {
        for (const ui::Key k : keys) {
            if (k == ui::Key::enter) {
                wait(ui::kMarkRestTicks);  // the player has looked
            }
            ui::InputEvent e;
            e.key = k;
            stack.handle(e);
        }
    }
    void wait(int ticks) {
        for (int i = 0; i < ticks && !stack.finished(); ++i) {
            stack.tick();
        }
    }
};

}  // namespace

TEST_CASE("research: the advisor is answered with keys alone in the Remake, Classic knows none (#1412)",
          "[ui][research][mark]") {
    using ui::Key;
    Box box("research-keys");
    box.view.slots[1] = slot_of(29, {{13, false, false}, {66, false, false}});
    box.view.slots[2] = slot_of(30, {{14, false, false}, {15, false, false}, {16, false, false}});
    box.view.slots[2].all_lines = true;
    box.view.slots[3] = slot_of(31, {{70, false, false}});
    box.load();
    auto art = std::make_shared<ui::ResearchBoxArt>(*box.art);
    auto scientist = std::make_shared<ui::ResearchAdvisorArt>();
    scientist->scientist.fill(77);
    art->advisor = scientist;
    art->cancel = {};

    KeyPlay play(art, box.view);
    play.wait(100);
    CHECK_FALSE(play.screen->state().slot);  // nothing is marked before the first key
    play.press({Key::down});
    CHECK(play.screen->state().slot == std::optional<std::size_t>{1});  // the first line there is, with its light
    CHECK(play.screen->state().line[1] == 0);
    CHECK(play.stack.marked_place());
    play.press({Key::down});
    CHECK(play.screen->state().line[1] == 1);
    play.press({Key::escape});  // an answer is needed
    CHECK(play.stack.size() == 1);
    play.press({Key::enter});
    CHECK_FALSE(play.stack.marked_place());  // while the choice blinks
    play.wait(60);
    CHECK(play.stack.finished());
    CHECK(play.field == 29);
    CHECK(play.app == 66);

    // A project that gives all its lines is one place: head, lines, the next head.
    KeyPlay whole(art, box.view);
    whole.press({Key::tab});
    const std::size_t places = whole.screen->mark_fields().places.size();
    CHECK(places == 8 + 2 + 1 + 1);
    whole.press({Key::down, Key::down, Key::down});  // the second line, the head of slot 3, its line
    CHECK(whole.screen->state().slot == std::optional<std::size_t>{3});
    whole.press({Key::left});
    CHECK(whole.screen->state().slot == std::optional<std::size_t>{2});
    whole.press({Key::enter});
    whole.wait(60);
    CHECK(whole.field == 30);

    // Classic: Enter is a click where the pointer is, everything else does nothing.
    KeyPlay classic(art, box.view, true);
    classic.press({Key::down, Key::tab, Key::enter, Key::space, Key::enter});
    classic.wait(60);
    CHECK_FALSE(classic.stack.marked_place());
    CHECK_FALSE(classic.screen->state().slot);
    CHECK(classic.field == -1);
}

TEST_CASE("research: every line of every slot is reached with the arrows and is the one that is taken (#1412)",
          "[ui][research][mark]") {
    Box box("research-keys-all");
    for (std::size_t s = 0; s < box.view.slots.size(); ++s) {
        std::vector<sim::ResearchLine> lines;
        for (std::size_t i = 0; i < 1 + s % 4; ++i) {
            lines.push_back({static_cast<std::uint16_t>(10 + 4 * s + i), false, false});
        }
        box.view.slots[s] = slot_of(static_cast<std::uint8_t>(20 + s), lines);
    }
    box.load();
    KeyPlay play(box.art, box.view);
    play.press({ui::Key::tab});
    std::vector<int> met;
    const std::size_t places = play.screen->mark_fields().places.size();
    for (std::size_t n = 0; n < places; ++n) {
        if (const auto slot = play.screen->state().slot) {
            met.push_back(static_cast<int>(10 + 4 * *slot + play.screen->state().line[*slot]));
        }
        play.press({ui::Key::tab});
    }
    std::ranges::sort(met);
    CHECK(met == std::vector<int>{10, 14, 15, 18, 19, 20, 22, 23, 24, 25, 26, 30, 31, 34, 35, 36, 38, 39, 40, 41});
    // The arrows reach every place, too.
    const auto rects = play.screen->mark_fields().places;
    std::vector<bool> seen(rects.size());
    std::vector<std::size_t> open{0};
    seen[0] = true;
    while (!open.empty()) {
        const std::size_t at = open.back();
        open.pop_back();
        for (const auto step : {ui::MarkStep::left, ui::MarkStep::right, ui::MarkStep::up, ui::MarkStep::down}) {
            const std::size_t to = ui::next_place(rects, at, step);
            if (!seen[to]) {
                seen[to] = true;
                open.push_back(to);
            }
        }
    }
    CHECK(std::ranges::count(seen, false) == 0);
}

TEST_CASE("research: the list of a column opens, turns its pages and closes with keys (#1412)",
          "[ui][research][mark]") {
    using ui::Key;
    Box box("research-keys-list");
    box.view.slots[0] = slot_of(29, {{13, false, false}});
    box.load();
    auto art = std::make_shared<ui::ResearchBoxArt>(*box.art);
    art->lists[0].pages = 3;
    KeyPlay play(art, box.view);
    play.press({Key::up, Key::up, Key::enter});  // shown on the line, then its head
    REQUIRE(play.screen->state().list);
    CHECK(play.screen->state().list->slot == 0);
    play.press({Key::page_down, Key::page_down});
    CHECK(play.screen->state().list->page == 2);
    play.press({Key::page_down});
    CHECK(play.screen->state().list->page == 2);
    play.press({Key::page_up});
    CHECK(play.screen->state().list->page == 1);
    CHECK(play.stack.marked_place());  // the two arrows of the list
    play.press({Key::escape});
    play.wait(30);
    CHECK_FALSE(play.screen->state().list);
    CHECK(play.stack.marked_place());
    CHECK(play.screen->marked() == 0);  // on the head again
    play.press({Key::escape});
    CHECK(play.stack.finished());
}

TEST_CASE("research: Enter on the arrow of a list goes on to its last page, and closing gives the mark back (#1412)",
          "[ui][research][mark]") {
    using ui::Key;
    Box box("research-keys-pages");
    for (std::size_t s = 0; s < 5; ++s) {
        box.view.slots[s] =
            slot_of(static_cast<std::uint8_t>(25 + s), {{static_cast<std::uint16_t>(13 + s), false, false}});
    }
    box.load();
    auto art = std::make_shared<ui::ResearchBoxArt>(*box.art);
    art->lists[4].pages = 3;
    KeyPlay play(art, box.view);
    play.press({Key::tab});
    constexpr std::size_t head = 8;  // of the fifth column: each one has a head and one line
    REQUIRE(play.screen->mark_fields().places.size() > head);
    while (play.screen->marked() != head) {
        play.press({Key::tab});
    }
    const auto page = [&] {
        return play.screen->state().list ? static_cast<int>(play.screen->state().list->page) : -1;
    };
    const auto enter = [&] {
        play.wait(40);
        play.press({Key::enter});
    };
    enter();
    CHECK(page() == 0);
    CHECK(play.screen->state().list->slot == 4);
    enter();
    CHECK(page() == 1);
    enter();
    CHECK(page() == 2);  // not back to the first one
    enter();
    CHECK(page() == 1);  // the last page has only the way back
    enter();
    CHECK(page() == 0);
    play.press({Key::escape});
    play.wait(40);
    CHECK(page() == -1);
    CHECK(play.screen->marked() == head);
    CHECK(play.field == -1);
}

// Seen in the original on 2026-12-29 (#2437): what lies under the pointer at the release counts, whatever was pressed.
TEST_CASE("research box: Classic's click is one of the place it ends on", "[ui][research][classic][clicks]") {
    Box box("research-parts");
    box.view.slots[0] = slot_of(29, {{13, false, true}, {66, false, false}});
    box.load();
    constexpr render::Point kBeside{20, 200}, kLine{200, 60}, kHeader{103, 31};
    const render::Point cancel{ui::kResearchCancelRect.x + 5, ui::kResearchCancelRect.y + 5};
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        const auto slid = [&](render::Point from, render::Point to) {
            std::string out;
            ui::ScreenStack stack;
            stack.set_original_keys([classic] { return classic; });
            auto made = std::make_unique<ui::ResearchBoxScreen>(box.art, box.view);
            made->set_pick_handler([&out](std::uint8_t, std::uint16_t) {
                out += "picked ";
                return ui::Transition::stay();
            });
            const ui::ResearchBoxScreen& s = *made;
            stack.push(std::move(made));
            test::mouse_part(stack, test::MouseType::mouse_down, from);
            test::mouse_part(stack, test::MouseType::mouse_move, to);
            test::mouse_part(stack, test::MouseType::mouse_up, to);
            for (int n = 0; n < 200 && !stack.finished(); ++n) {
                stack.tick();
            }
            if (stack.finished()) {
                return out + "closed";
            }
            return out + (s.state().list ? "list" : "");
        };
        CHECK(slid(kBeside, cancel) == (classic ? "closed" : ""));
        CHECK(slid(kLine, cancel) == (classic ? "closed" : ""));
        CHECK(slid(cancel, kHeader) == (classic ? "list" : ""));
        CHECK(slid(cancel, kLine) == (classic ? "picked " : ""));
        CHECK(slid(kLine, kBeside).empty());
        CHECK(slid(cancel, cancel) == "closed");
        CHECK(slid(kLine, kLine) == "picked ");
    }
}

// The release that comes while a list closes ends the hold: nothing looks pressed under the pointer afterwards (#2437).
TEST_CASE("research box: a button let go while the list closes is not held any more", "[ui][research][classic]") {
    Box box("research-list-held");
    box.view.slots[0] = slot_of(29, {{13, false, true}, {66, false, false}});
    box.load();
    ui::ResearchBoxScreen screen(box.art, box.view);  // asked directly: Classic's rules
    const auto send = [&screen](ui::InputEvent::Type type, render::Point at) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        (void)screen.handle(e);
    };
    using Type = ui::InputEvent::Type;
    constexpr render::Point kHeader{103, 31}, kBeside{20, 200};
    send(Type::mouse_down, kHeader);
    send(Type::mouse_up, kHeader);
    for (int t = 0; t < 60; ++t) {
        (void)screen.tick();
    }
    REQUIRE(screen.state().list);
    send(Type::mouse_down, kBeside);
    ui::InputEvent escape;
    escape.type = Type::key_down;
    escape.key = ui::Key::escape;
    (void)screen.handle(escape);
    send(Type::mouse_up, kBeside);
    for (int t = 0; t < 60; ++t) {
        (void)screen.tick();
    }
    REQUIRE_FALSE(screen.state().list);
    send(Type::mouse_move, kHeader);
    CHECK_FALSE(screen.state().header_pressed);
    send(Type::mouse_move, {ui::kResearchCancelRect.x + 5, ui::kResearchCancelRect.y + 5});
    CHECK_FALSE(screen.state().cancel_pressed);
}

// As in the GAME menu: seen in the original on 2026-12-31 (docs/re/input-fields.md). In the Remake it does nothing.
TEST_CASE("research box: Classic keeps a letter pressed while the picked line blinks (#2603)",
          "[ui][research][classic][clicks]") {
    Box box("research-kept-key");
    box.view.slots[0] = slot_of(29, {{13, false, true}, {66, false, false}});
    box.load();
    // The map: it writes down its keys.
    struct Map final : ui::Screen {
        explicit Map(std::string& to) : keys(&to) {}
        [[nodiscard]] std::string_view name() const noexcept override { return "map"; }
        ui::Transition handle(const ui::InputEvent& e) override {
            if (e.type == ui::InputEvent::Type::key_down) {
                *keys += e.character;
            }
            return ui::Transition::stay();
        }
        void draw(ui::Surface& /*surface*/) override {}
        std::string* keys;
    };
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        std::string keys;
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        stack.push(std::make_unique<Map>(keys));
        auto made = std::make_unique<ui::ResearchBoxScreen>(box.art, box.view);
        made->set_pick_handler([](std::uint8_t, std::uint16_t) { return ui::Transition::pop(); });
        stack.push(std::move(made));
        constexpr render::Point kLine{200, 60};
        test::mouse_part(stack, test::MouseType::mouse_down, kLine);
        if (classic) {
            test::type_letters(stack, "p");
        }
        test::mouse_part(stack, test::MouseType::mouse_up, kLine);
        for (int n = 0; n < 20; ++n) {
            stack.tick();
        }
        CHECK(stack.size() == 2);  // the line blinks
        test::type_letters(stack, "t");
        CHECK(keys.empty());
        for (int n = 0; n < 40; ++n) {
            stack.tick();
        }
        CHECK(stack.size() == 1);
        CHECK(keys == (classic ? "pt" : ""));  // in their order
    }
}

// Seen in the original on 2026-12-31: the click beside the list closes it, Escape typed meanwhile then closes the box.
TEST_CASE("research box: Classic keeps a key pressed while the list closes (#2603)",
          "[ui][research][classic][clicks]") {
    Box box("research-list-key");
    box.view.slots[0] = slot_of(29, {{13, false, true}, {66, false, false}});
    box.load();
    struct Map final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "map"; }
        ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
        void draw(ui::Surface& /*surface*/) override {}
    };
    const ui::InputEvent escape{.type = ui::InputEvent::Type::key_down, .key = ui::Key::escape};
    for (const bool while_held : {true, false}) {
        CAPTURE(while_held);
        ui::ScreenStack stack;
        stack.set_original_keys([] { return true; });
        stack.push(std::make_unique<Map>());
        auto made = std::make_unique<ui::ResearchBoxScreen>(box.art, box.view);
        const ui::ResearchBoxScreen& screen = *made;
        stack.push(std::move(made));
        const auto wait = [&stack] {
            for (int n = 0; n < 60; ++n) {
                stack.tick();
            }
        };
        constexpr render::Point kHeader{103, 31}, kBeside{20, 200};
        test::mouse_part(stack, test::MouseType::mouse_down, kHeader);
        test::mouse_part(stack, test::MouseType::mouse_up, kHeader);
        wait();
        REQUIRE(screen.state().list);
        test::mouse_part(stack, test::MouseType::mouse_down, kBeside);
        if (while_held) {
            stack.handle(escape);
        }
        test::mouse_part(stack, test::MouseType::mouse_up, kBeside);
        if (!while_held) {
            stack.handle(escape);
        }
        CHECK(stack.size() == 2);
        wait();
        CHECK(stack.size() == 1);
    }
}
