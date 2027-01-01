// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's boxes of the ship design screen without game data: the look of the weapon box for all of them (#2989),
// sorting by a click on a heading (#2988) and the window with the turning picture (#2990). Each test also says that the
// original's boxes, which Classic has, know nothing of it.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "key_walk.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/design_frame.hpp"
#include "openmoo2/ui/design_picture.hpp"
#include "openmoo2/ui/design_sort.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"

using namespace openmoo2;
using Hit = ui::DesignBoxHit;
using Kind = Hit::Kind;
using ui::DesignColumn;

namespace {

const content::GameRules& rules() {
    static const content::GameRules r = [] {
        auto loaded = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded.has_value());
        return *loaded;
    }();
    return r;
}

// An empire that knows everything; its design has weapon 3 in the first slot and special system 5.
sim::DesignEditor editor() {
    constexpr int kTechState = 0x117;
    sim::DesignState state;
    state.players = sim::RecordTable(sim::kDesignPlayerRecord, 8);
    state.ships = sim::RecordTable(sim::kDesignShipRecord, 1);
    for (int t = 1; t < 210; ++t) {
        state.players.w8(0, kTechState + t, 3);
    }
    const int at = 0x326;
    state.players.w8(0, at, 'A');
    state.players.w8(0, at + 0x10, 3);
    state.players.w8(0, at + 0x1C, 3);
    state.players.w8(0, at + 0x1E, 1);
    state.players.w8(0, at + 0x1F, 1);
    state.players.w8(0, at + 0x20, 1);
    sim::DesignEditor out{rules().design, rules().combat, std::move(state), 0, 0};
    REQUIRE(out.pick_special(0, 5) == sim::DesignPick::done);
    return out;
}

// Words of our own in the places of the data's: in turn from the end of the alphabet and from its beginning, some with
// an umlaut (in the codes of the fonts), one with a blank before it, several alike.
std::string made_up(std::size_t id) {
    const std::array<std::string, 6> words{"Zulu", "\xC4ther", "alpha", " Bravo", "\xD6l", "Mike"};
    return words[id % words.size()];
}
std::shared_ptr<const ui::ShipDesignArt> art() {
    auto out = std::make_shared<ui::ShipDesignArt>();
    std::vector<std::string> names(600);
    std::vector<std::string> texts(40);
    std::vector<std::string> notes(46);
    for (std::size_t k = 0; k < names.size(); ++k) {
        names[k] = made_up(k * 5);
    }
    for (std::size_t k = 0; k < texts.size(); ++k) {
        texts[k] = k % 7 == 0 ? std::string{} : made_up(k);
    }
    for (std::size_t k = 0; k < notes.size(); ++k) {
        notes[k] = k % 5 == 0 ? std::string{} : made_up(k * 7);
    }
    out->texts.names = std::make_shared<const std::vector<std::string>>(std::move(names));
    out->texts.descriptions = std::make_shared<const std::vector<std::string>>(std::move(texts));
    out->boxes.weapon_notes = std::make_shared<const std::vector<std::string>>(std::move(notes));
    return out;
}

// The screen with the boxes of the Remake, or those of the original.
struct Bench {
    ui::ShipDesignScreen screen;
    std::shared_ptr<ui::DesignScreenMemory> memory = std::make_shared<ui::DesignScreenMemory>();
    explicit Bench(bool own = true, bool fills = true)
        : screen(editor(), art(), {}, [](const sim::DesignEditor&) { return ui::Transition::pop(); }) {
        screen.set_memory(memory);
        screen.set_own_boxes(own);
        if (fills) {
            screen.set_fill([](sim::DesignEditor&) {});
        }
    }

    void send(ui::InputEvent::Type type, render::Point at, ui::MouseButton button = ui::MouseButton::left) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.button = button;
        screen.handle(e);
    }
    void click(render::Point at, ui::MouseButton button = ui::MouseButton::left) {
        send(ui::InputEvent::Type::mouse_move, at);
        send(ui::InputEvent::Type::mouse_down, at, button);
        send(ui::InputEvent::Type::mouse_up, at, button);
    }
    void press(ui::Key key) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = key;
        screen.handle(e);
    }
    // On a canvas of 640x480 the lines of the editor stand here.
    void open_weapon() { click({300, 175}); }
    void open_special() { click({300, 325}); }

    [[nodiscard]] std::vector<ui::DesignBoxField> fields() const {
        return screen.weapon_box() != nullptr    ? screen.weapon_box()->fields()
               : screen.special_box() != nullptr ? screen.special_box()->fields()
                                                 : screen.part_box()->fields();
    }
    [[nodiscard]] std::optional<render::Point> place(const Hit& hit) const {
        for (const ui::DesignBoxField& f : fields()) {
            if (f.hit == hit) {
                return render::Point{f.rect.x + f.rect.w / 2, f.rect.y + f.rect.h / 2};
            }
        }
        return std::nullopt;
    }
    void sort(DesignColumn column) {
        const auto at = place({.kind = Kind::heading, .index = static_cast<int>(column)});
        REQUIRE(at.has_value());
        click(*at);
    }
    [[nodiscard]] std::vector<int> order() const {
        std::vector<int> out;
        if (const auto* box = screen.weapon_box()) {
            std::ranges::transform(box->rows, std::back_inserter(out), &ui::DesignWeaponRow::weapon);
        } else {
            std::ranges::transform(screen.special_box()->options, std::back_inserter(out),
                                   &sim::DesignSpecialOption::special);
        }
        return out;
    }
    [[nodiscard]] bool in_sight(int line) const { return place({.kind = Kind::row, .index = line}).has_value(); }
};

int line_of(const std::vector<int>& order, int part) {
    return static_cast<int>(std::ranges::find(order, part) - order.begin());
}

}  // namespace

TEST_CASE("design boxes: all boxes stand where the weapon box stands (#2989)", "[ui][ship_design][design_boxes]") {
    Bench b;
    b.open_weapon();
    REQUIRE(b.screen.weapon_box() != nullptr);
    const auto weapons = ui::own_box_place(*b.screen.weapon_box());
    const auto first_weapon = b.place({.kind = Kind::row, .index = b.screen.weapon_box()->scroll.first()});
    const auto second_weapon = b.place({.kind = Kind::row, .index = b.screen.weapon_box()->scroll.first() + 1});
    const auto up = b.place({.kind = Kind::up});
    b.press(ui::Key::escape);
    b.open_special();
    REQUIRE(b.screen.special_box() != nullptr);
    const auto systems = ui::own_box_place(*b.screen.special_box());
    CHECK(systems.box.x == weapons.box.x);
    CHECK(systems.box.y == weapons.box.y);
    CHECK(systems.box.w == weapons.box.w);
    CHECK(systems.list == weapons.list);
    CHECK(systems.box.h < weapons.box.h);  // without the arcs and modifications
    CHECK(b.place({.kind = Kind::row, .index = 0}) == first_weapon);
    CHECK(b.place({.kind = Kind::row, .index = 1}) == second_weapon);
    CHECK(b.place({.kind = Kind::up}) == up);
    // Every part of it lies in the box, no two share a point, and CANCEL stands below the list.
    const auto all = b.fields();
    for (std::size_t k = 0; k < all.size(); ++k) {
        const render::Rect& r = all[k].rect;
        CHECK(systems.box.contains({r.x, r.y}));
        CHECK(systems.box.contains({r.x + r.w - 1, r.y + r.h - 1}));
        for (std::size_t other = k + 1; other < all.size(); ++other) {
            const render::Rect& o = all[other].rect;
            CHECK((r.x + r.w <= o.x || o.x + o.w <= r.x || r.y + r.h <= o.y || o.y + o.h <= r.y));
        }
    }
    const auto cancel = b.place({.kind = Kind::cancel});
    REQUIRE(cancel.has_value());
    CHECK(cancel->y > systems.list.y + systems.list.h);
    b.click(*cancel);
    CHECK(b.screen.special_box() == nullptr);
    // A click on a line still takes the system at once; one beside the box closes it.
    b.open_special();
    b.click(*b.place({.kind = Kind::row, .index = 1}));
    CHECK(b.screen.special_box() == nullptr);
    CHECK(b.screen.design().special_at(0) == 0);
    b.open_special();
    b.click({systems.box.x + 100, systems.box.y + systems.box.h + 20});
    CHECK(b.screen.special_box() == nullptr);
}

TEST_CASE("design boxes: shields and computers have the same look and take the same click (#2989)",
          "[ui][ship_design][design_boxes]") {
    for (const bool computer : {false, true}) {
        CAPTURE(computer);
        const render::Point name{520, computer ? 105 : 75};
        Bench own;
        Bench original(false);
        own.click(name);
        original.click(name);
        REQUIRE(own.screen.part_box() != nullptr);
        REQUIRE(original.screen.part_box() != nullptr);
        CHECK(own.screen.part_box()->options.size() == original.screen.part_box()->options.size());
        // Another line pitch and another edge on the left than the original's box.
        CHECK(own.place({.kind = Kind::row, .index = 0}) != original.place({.kind = Kind::row, .index = 0}));
        CHECK(own.place({.kind = Kind::cancel}) != original.place({.kind = Kind::cancel}));
        for (Bench* const b : {&own, &original}) {
            b->click(*b->place({.kind = Kind::row, .index = 1}));
            CHECK(b->screen.part_box() == nullptr);
        }
        CHECK(own.screen.design().spec() == original.screen.design().spec());
    }
}

TEST_CASE("design boxes: the original's boxes stay at their places (#2989, #2988)",
          "[ui][ship_design][design_boxes][classic]") {
    Bench b(false, false);
    b.open_special();
    REQUIRE(b.screen.special_box() != nullptr);
    CHECK_FALSE(b.screen.special_box()->own);
    CHECK(b.place({.kind = Kind::row, .index = 0}) == render::Point{28 + 280, 67 + 89 + 8});
    CHECK(b.place({.kind = Kind::row, .index = 1}) == render::Point{28 + 280, 67 + 89 + 24});
    const auto no_heading = [&b] {
        return std::ranges::none_of(b.fields(), [](const auto& f) { return f.hit.kind == Kind::heading; });
    };
    CHECK(no_heading());
    b.press(ui::Key::escape);
    b.open_weapon();
    CHECK(no_heading());
    // A sort that the Remake has chosen counts for nothing there.
    b.press(ui::Key::escape);
    const std::vector<int> before = [&b] {
        b.open_weapon();
        auto out = b.order();
        b.press(ui::Key::escape);
        return out;
    }();
    b.memory->weapon_sort.press(DesignColumn::name);
    b.memory->special_sort.press(DesignColumn::name);
    b.open_weapon();
    CHECK(b.order() == before);
}

TEST_CASE("design sort: three clicks go round, another heading begins anew (#2988)", "[ui][design_boxes]") {
    ui::DesignSort sort;
    sort.press(DesignColumn::cost);
    CHECK(sort == ui::DesignSort{.column = DesignColumn::cost});
    CHECK_FALSE(sort.rises());  // the largest first
    sort.press(DesignColumn::cost);
    CHECK(sort == ui::DesignSort{.column = DesignColumn::cost, .turned = true});
    CHECK(sort.rises());
    sort.press(DesignColumn::name);
    CHECK(sort == ui::DesignSort{.column = DesignColumn::name});
    CHECK(sort.rises());  // from A to Z
    sort.press(DesignColumn::name);
    CHECK_FALSE(sort.rises());
    sort.press(DesignColumn::name);
    CHECK(sort == ui::DesignSort{});
}

TEST_CASE("design boxes: every column sorts both ways and only the order changes (#2988)",
          "[ui][ship_design][design_boxes]") {
    const auto words = [](const std::string& text) { return ui::design_words_key(text, DataLanguage::german); };
    for (const bool weapons : {true, false}) {
        for (const auto column :
             {DesignColumn::name, DesignColumn::damage, DesignColumn::cost, DesignColumn::space, DesignColumn::text}) {
            if (!weapons && column == DesignColumn::damage) {
                continue;
            }
            CAPTURE(weapons, static_cast<int>(column));
            Bench b;
            const auto texts = art();
            weapons ? b.open_weapon() : b.open_special();
            const sim::DesignSpec spec = b.screen.design().spec();
            const std::vector<int> first = b.order();
            const int chosen = weapons ? 3 : 5;
            // What a line has in the column, worked out from what it stands for.
            const auto key_of = [&](int line) -> ui::DesignSortKey {
                const auto k = static_cast<std::size_t>(line);
                if (weapons) {
                    const ui::DesignWeaponRow& r = b.screen.weapon_box()->rows[k];
                    switch (column) {
                        case DesignColumn::damage:
                            return r.damage.text ? ui::DesignSortKey{} : ui::DesignSortKey{.number = r.damage.high};
                        case DesignColumn::cost:
                            return {.number = r.cost};
                        case DesignColumn::space:
                            return {.number = r.space};
                        case DesignColumn::text:
                            return words((*texts->boxes.weapon_notes)[static_cast<std::size_t>(r.weapon)]);
                        case DesignColumn::name:
                            break;
                    }
                    return words(texts->texts.name(ui::kDesignNameWeapon + static_cast<std::size_t>(r.weapon)));
                }
                const sim::DesignSpecialOption& o = b.screen.special_box()->options[k];
                const auto id = static_cast<std::size_t>(o.special);
                return column == DesignColumn::cost    ? ui::DesignSortKey{.number = o.cost}
                       : column == DesignColumn::space ? ui::DesignSortKey{.number = o.space}
                       : column == DesignColumn::text  ? words(texts->texts.description(id))
                                                       : words(texts->texts.name(ui::kDesignNameSpecial + id));
            };
            for (const bool turned : {false, true}) {
                CAPTURE(turned);
                b.sort(column);
                const std::vector<int> now = b.order();
                CHECK(now[0] == ui::kDesignFillLine);
                CHECK(now[1] == 0);
                CHECK(now != first);
                CHECK(std::ranges::is_permutation(now, first));
                int wrong = 0;
                for (int line = 2; line + 1 < static_cast<int>(now.size()); ++line) {
                    const ui::DesignSortKey a = key_of(line);
                    const ui::DesignSortKey z = key_of(line + 1);
                    const bool same = a.number == z.number && a.words == z.words;
                    const bool kept = line_of(first, now[static_cast<std::size_t>(line)]) <
                                      line_of(first, now[static_cast<std::size_t>(line) + 1]);
                    wrong += same ? (kept ? 0 : 1) : ui::design_sorts_before(a, z, turned) ? 0 : 1;
                    wrong += a.empty() && !z.empty() ? 1 : 0;  // what has none stands at the end, both ways
                }
                CHECK(wrong == 0);
                CHECK(b.in_sight(line_of(now, chosen)));
                if (weapons) {
                    CHECK(b.screen.weapon_box()->choice.weapon == chosen);
                }
            }
            b.sort(column);
            CHECK(b.order() == first);
            CHECK(b.in_sight(line_of(first, chosen)));
            CHECK(b.screen.design().spec() == spec);
        }
    }
}

TEST_CASE("design boxes: the order of words knows umlauts, blanks and small letters (#2988)", "[ui][design_boxes]") {
    const auto key = [](const char* text) { return ui::design_words_key(text, DataLanguage::german); };
    CHECK(ui::design_sorts_before(key("\xC4ther"), key("Bravo"), false));
    CHECK(ui::design_sorts_before(key("alpha"), key("Bravo"), false));
    CHECK(ui::design_sorts_before(key("Mike"), key("\xD6l"), false));
    CHECK(ui::design_sorts_before(key("alpha"), key(" Bravo"), false));  // not before all others
    CHECK(ui::design_sorts_before(key("Zulu"), key("alpha"), true));
    CHECK(ui::design_sorts_before(key("Zulu"), key(""), false));
    CHECK(ui::design_sorts_before(key("Zulu"), key(""), true));
}

TEST_CASE("design boxes: the order stays for the next box, filters and choices work in it (#2988)",
          "[ui][ship_design][design_boxes]") {
    Bench b;
    b.open_weapon();
    b.sort(DesignColumn::space);
    const std::vector<int> sorted = b.order();
    // A line stands for what it shows: the click chooses this weapon, and the order does not jump.
    int line = b.screen.weapon_box()->scroll.first() + 4;
    line += sorted[static_cast<std::size_t>(line)] == 3 ? 1 : 0;  // a click on the chosen one would take it
    const int wanted = sorted[static_cast<std::size_t>(line)];
    b.click(*b.place({.kind = Kind::row, .index = line}));
    CHECK(b.screen.weapon_box()->choice.weapon == wanted);
    CHECK(b.order() == sorted);
    // Without beams the others keep their order.
    b.click(*b.place({.kind = Kind::filter, .index = 0}));
    std::vector<int> others;
    std::ranges::copy_if(sorted, std::back_inserter(others),
                         [&](int weapon) { return weapon <= 0 || b.screen.design().weapon_kind(weapon) != 0; });
    CHECK(b.order() == others);
    b.click(*b.place({.kind = Kind::filter, .index = 0}));
    b.press(ui::Key::escape);
    // The special systems have a choice of their own; that of the weapons is still there.
    b.open_special();
    const std::vector<int> systems = b.order();
    b.sort(DesignColumn::name);
    CHECK(b.order() != systems);
    const std::vector<int> by_name = b.order();
    b.press(ui::Key::escape);
    b.open_weapon();
    CHECK(b.screen.weapon_box()->sort == ui::DesignSort{.column = DesignColumn::space});
    b.press(ui::Key::escape);
    b.open_special();
    CHECK(b.order() == by_name);
}

TEST_CASE("design boxes: the headings are places of the keyboard (#2988)", "[ui][ship_design][design_boxes][mark]") {
    for (const bool own : {true, false}) {
        CAPTURE(own);
        Bench b(own);
        b.open_weapon();
        const ui::MarkFields marks = b.screen.mark_fields();
        std::size_t found = 0;
        for (const ui::DesignBoxField& f : b.fields()) {
            found += f.hit.kind == Kind::heading && std::ranges::find(marks.places, f.rect) != marks.places.end()
                         ? std::size_t{1}
                         : std::size_t{0};
        }
        CHECK(found == (own ? ui::kDesignColumns : std::size_t{0}));
        CHECK(marks.first < marks.places.size());
        CHECK(marks.in_list(marks.first));  // the mark still begins in the list
    }
}

namespace {

// A turning picture of twelve frames, each of another colour, and a still one like the third.
ui::DesignPicture turning() {
    auto turn = std::make_shared<ui::TurningPicture>();
    turn->whole = true;
    turn->palette.start = ui::kTurningColours;
    for (std::uint8_t k = 0; k < 12; ++k) {
        turn->palette.colours.push_back({static_cast<std::uint8_t>(5 * k), 0, 63});
        ui::PixelImage frame({20, 20});
        for (std::int32_t y = 0; y < 20; ++y) {
            for (std::int32_t x = 0; x <= k + 4; ++x) {
                frame.set(x, y, static_cast<std::int16_t>(ui::kTurningColours + k));
            }
        }
        turn->frames.push_back(std::move(frame));
    }
    return {.turning = std::move(turn)};
}

// The bench with pictures for every technology with an even number.
struct Pictures : Bench {
    bool moves = true;
    explicit Pictures(bool own = true) : Bench(own) {
        screen.set_pictures([](int tech) { return tech % 2 == 0 ? std::optional{turning()} : std::nullopt; },
                            [this] { return moves; });
    }
    [[nodiscard]] int tech_of(int line) const {
        const auto part = static_cast<std::size_t>(order()[static_cast<std::size_t>(line)]);
        return screen.weapon_box() != nullptr ? rules().design.weapon[part][0] : rules().design.special[part][0];
    }
    // The lines in sight whose technology has a picture, or has none.
    [[nodiscard]] std::vector<int> lines(bool with) const {
        std::vector<int> out;
        for (const ui::DesignBoxField& f : fields()) {
            if (f.hit.kind == Kind::row && order()[static_cast<std::size_t>(f.hit.index)] > 0 &&
                (tech_of(f.hit.index) % 2 == 0) == with) {
                out.push_back(f.hit.index);
            }
        }
        return out;
    }
    void right(int line) { click(*place({.kind = Kind::row, .index = line}), ui::MouseButton::right); }
};

}  // namespace

TEST_CASE("design picture: a right click on a line opens its picture, the next click only closes it (#2990)",
          "[ui][ship_design][design_boxes]") {
    for (const bool weapons : {true, false}) {
        CAPTURE(weapons);
        Pictures p;
        weapons ? p.open_weapon() : p.open_special();
        const sim::DesignSpec spec = p.screen.design().spec();
        const auto with = p.lines(true);
        const auto without = p.lines(false);
        REQUIRE(with.size() >= 2);
        REQUIRE_FALSE(without.empty());
        // None for the lines without a picture, and for the two at the top.
        p.right(without[0]);
        CHECK(p.screen.picture_window() == nullptr);
        for (int line = 0; line < 2; ++line) {
            if (p.in_sight(line)) {
                p.right(line);
                CHECK(p.screen.picture_window() == nullptr);
            }
        }
        p.right(with[0]);
        REQUIRE(p.screen.picture_window() != nullptr);
        CHECK(p.screen.picture_window()->tech() == p.tech_of(with[0]));
        CHECK(p.screen.help().areas.empty());  // so the next right click comes here
        // Another line: that one. The same line once more, or one without a picture: closed.
        p.right(with[1]);
        REQUIRE(p.screen.picture_window() != nullptr);
        CHECK(p.screen.picture_window()->tech() == p.tech_of(with[1]));
        p.right(with[1]);
        CHECK(p.screen.picture_window() == nullptr);
        p.right(with[0]);
        p.right(without[0]);
        CHECK(p.screen.picture_window() == nullptr);
        // A left click anywhere closes it and does nothing else: on a line, on CANCEL, beside the box.
        const int chosen = weapons ? p.screen.weapon_box()->choice.weapon : 0;
        for (const render::Point at : {*p.place({.kind = Kind::row, .index = with[1]}),
                                       *p.place({.kind = Kind::cancel}), render::Point{320, 2}}) {
            p.right(with[0]);
            REQUIRE(p.screen.picture_window() != nullptr);
            p.click(at);
            CHECK(p.screen.picture_window() == nullptr);
            REQUIRE((p.screen.weapon_box() != nullptr || p.screen.special_box() != nullptr));
            if (weapons) {
                CHECK(p.screen.weapon_box()->choice.weapon == chosen);
            }
        }
        // Escape closes the window first, then the box.
        p.right(with[0]);
        CHECK(p.screen.mark_fields().anywhere);
        p.press(ui::Key::escape);
        CHECK(p.screen.picture_window() == nullptr);
        CHECK((p.screen.weapon_box() != nullptr || p.screen.special_box() != nullptr));
        p.press(ui::Key::escape);
        CHECK(p.screen.weapon_box() == nullptr);
        CHECK(p.screen.special_box() == nullptr);
        CHECK(p.screen.design().spec() == spec);
    }
}

TEST_CASE("design picture: the original's boxes know no window, nor do shields (#2990)",
          "[ui][ship_design][design_boxes][classic]") {
    Pictures original(false);
    original.open_weapon();
    for (const int line : original.lines(true)) {
        original.right(line);
        CHECK(original.screen.picture_window() == nullptr);
    }
    Pictures own;
    own.click({520, 75});
    REQUIRE(own.screen.part_box() != nullptr);
    own.click(*own.place({.kind = Kind::row, .index = 1}), ui::MouseButton::right);
    CHECK(own.screen.picture_window() == nullptr);
    CHECK(own.screen.part_box() != nullptr);
}

TEST_CASE("design picture: it turns in the pace of the encyclopedia and is held as there (#2990)",
          "[ui][ship_design][design_boxes]") {
    Pictures p;
    p.open_weapon();
    p.right(p.lines(true)[0]);
    REQUIRE(p.screen.picture_window() != nullptr);
    const auto frame = [&p] { return p.screen.picture_window()->frame(); };
    const auto wait = [&p](int ticks) {
        for (int k = 0; k < ticks; ++k) {
            p.screen.tick();
        }
    };
    const std::size_t begin = frame();
    wait(ui::TurningPace::kTicks);
    CHECK(frame() == (begin + 1) % 12);
    wait(11 * ui::TurningPace::kTicks);
    CHECK(frame() == begin);  // a whole turn
    p.moves = false;
    wait(100);
    CHECK(frame() == begin);
    p.moves = true;
    ui::set_access_look({.calm = true});
    wait(100);
    const std::size_t calm = frame();
    ui::set_access_look({});
    CHECK(calm == begin);
    wait(ui::TurningPace::kTicks);
    CHECK(frame() == (begin + 1) % 12);
}

TEST_CASE("design picture: the window is square and stands beside the box, or over the right part of its list (#2990)",
          "[ui][ship_design][design_boxes]") {
    for (const render::Size canvas :
         {render::Size{640, 480}, {704, 528}, {854, 480}, {960, 540}, {960, 720}, {1280, 540}, {1280, 720}}) {
        INFO(canvas.w << " x " << canvas.h);
        for (const bool weapons : {true, false}) {
            Pictures p;
            p.screen.set_canvas(canvas);
            const ui::DesignPlaces& at = p.screen.places();
            p.click({300, weapons ? 175 : 325 + at.specials_y()});
            // The fields of the box are counted from its own frame.
            const auto line = p.lines(true).at(0);
            render::Point spot = *p.place({.kind = Kind::row, .index = line});
            spot.x += at.middle();
            spot.y += at.down() / 2;
            p.click(spot, ui::MouseButton::right);
            REQUIRE(p.screen.picture_window() != nullptr);
            const render::Rect w = p.screen.picture_window()->place();
            CHECK(w.w == w.h);
            CHECK(w.x + w.w <= canvas.w - 6);
            CHECK(w.y >= 6);
            CHECK(w.y + w.h <= canvas.h - 6);
            auto box = weapons ? ui::own_box_place(*p.screen.weapon_box()) : ui::own_box_place(*p.screen.special_box());
            const std::int32_t right = box.box.x + box.box.w + at.middle();
            if (canvas.w >= 960) {
                CHECK(w.x >= right + 6);
                CHECK(std::abs(2 * w.x + w.w - right - canvas.w) <= 1);  // as far from the box as from the edge
                CHECK(std::abs(2 * w.y + w.h - canvas.h) <= 1);
            } else {
                CHECK(w.x > canvas.w / 2);
                CHECK(w.x + w.w < box.list.x + box.list.w + at.middle());  // the scroll bar stays in sight
            }
            // Another size of the picture: it finds its new place.
            p.screen.set_canvas({640, 480});
            CHECK(p.screen.picture_window()->place().x + p.screen.picture_window()->place().w < 602);
        }
    }
}

TEST_CASE("design picture: it takes colours that nothing else uses (#2990)", "[ui][ship_design][design_boxes]") {
    for (const int used : {100, 250}) {  // with room for all, and with too little
        CAPTURE(used);
        ui::Surface surface;
        formats::Vga6Palette palette{};
        for (std::size_t k = 0; k < palette.size(); ++k) {
            palette[k] = {static_cast<std::uint8_t>(k % 64), static_cast<std::uint8_t>(k / 4), 0};
        }
        surface.set_palette(palette);
        for (std::int32_t y = 0; y < surface.height(); ++y) {
            for (std::int32_t x = 0; x < surface.width(); ++x) {
                surface.pixels().put({x, y}, static_cast<std::uint8_t>((x + y) % used));
            }
        }
        const ui::Surface before = surface;
        const render::Rect place{400, 100, 168, 168};
        ui::DesignPictureWindow window(turning(), 1, place);
        window.draw(surface, {});
        std::size_t changed = 0;
        bool blue = false;
        for (std::int32_t y = 0; y < surface.height(); ++y) {
            for (std::int32_t x = 0; x < surface.width(); ++x) {
                const std::uint8_t now = surface.pixels().at({x, y});
                if (!place.contains({x, y})) {
                    const std::uint8_t then = before.pixels().at({x, y});
                    changed += now != then || surface.palette()[now] != before.palette()[then] ? std::size_t{1}
                                                                                               : std::size_t{0};
                }
                blue = blue || surface.palette()[now] == formats::Vga6{0, 0, 63};
            }
        }
        CHECK(changed == 0);
        CHECK((blue || used > 200));
    }
}

TEST_CASE("design frame: the window is closed all round and black inside (#2990)", "[ui][design_boxes]") {
    // Pictures as large as the original's, all of one colour.
    const auto plate = [](render::Size size, std::uint8_t colour) {
        render::Sprite s;
        s.size = size;
        s.coding = render::Sprite::Coding::raw;
        s.bytes.assign(static_cast<std::size_t>(size.w * size.h), colour);
        return s;
    };
    const render::Sprite top = plate({636, 54}, 7);
    const render::Sprite middle = plate({636, 160}, 8);
    const render::Sprite low = plate({636, 193}, 9);
    for (const std::int32_t side : {144, 168, 171, 240}) {
        CAPTURE(side);
        const ui::PixelImage window = ui::make_design_window(top, middle, low, side);
        const render::Rect inside = ui::design_window_inside(side);
        std::size_t wrong = 0;
        for (std::int32_t y = 0; y < side; ++y) {
            for (std::int32_t x = 0; x < side; ++x) {
                const std::int16_t v = window.at(x, y);
                const bool open = v == ui::PixelImage::kClear || (v == 0 && !inside.contains({x, y}));
                wrong += open ? std::size_t{1} : std::size_t{0};
            }
        }
        CHECK(wrong == 0);
        CHECK(window.at(side / 2, side / 2) == 0);
    }
    const ui::PixelImage strip = ui::make_design_strip(top, low);
    CHECK(strip.size == render::Size{636, ui::kDesignStripHeight});
    CHECK(std::ranges::find(strip.pixels, ui::PixelImage::kClear) == strip.pixels.end());
    CHECK(ui::make_design_top(top, plate({633, 55}, 6)).at(300, 30) == 6);
}

TEST_CASE("design boxes with keys: a heading sorts and keeps the light, Shift + Enter shows the picture (#2988, #2990)",
          "[ui][ship_design][design_boxes][mark]") {
    using ui::Key;
    auto made = std::make_unique<ui::ShipDesignScreen>(editor(), art(), ui::ShipDesignScreen::Open{},
                                                       [](const sim::DesignEditor&) { return ui::Transition::pop(); });
    made->set_own_boxes(true);
    made->set_pictures([](int) { return std::optional{turning()}; }, [] { return true; });
    const ui::ShipDesignScreen& s = *made;
    openmoo2::test::KeyWalk keys(std::move(made));
    keys.to_area(2);  // the weapons
    keys.press({Key::enter});
    REQUIRE(s.weapon_box() != nullptr);
    CHECK(openmoo2::test::arrows_reach_areas(s.mark_fields()));
    CHECK(keys.area() == 0);
    const auto line = s.marked_name();
    keys.explain();
    REQUIRE(s.picture_window() != nullptr);
    keys.press({Key::escape});
    CHECK(s.picture_window() == nullptr);
    REQUIRE(s.weapon_box() != nullptr);
    keys.wait(1);
    CHECK(s.marked_name() == line);
    keys.explain();
    REQUIRE(s.picture_window() != nullptr);
    keys.press({Key::enter});
    CHECK(s.picture_window() == nullptr);
    REQUIRE(s.weapon_box() != nullptr);
    CHECK(s.weapon_box()->choice.weapon == 3);
    // Tab leads from the list to the headings.
    keys.press({Key::tab});
    const auto heading = s.marked_name();
    CHECK(heading != line);
    keys.press({Key::enter});
    CHECK(s.weapon_box()->sort == ui::DesignSort{.column = DesignColumn::name});
    CHECK(s.marked_name() == heading);
    keys.press({Key::enter});
    CHECK(s.weapon_box()->sort.turned);
    CHECK(s.marked_name() == heading);
}
