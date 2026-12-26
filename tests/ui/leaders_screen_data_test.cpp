// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the leaders screen with DOSBox captures of the original (needs the player's own data and
// saves, owner's PC only; docs/re/leaders-screen.md "Verification"). Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_LEADERS_SCREEN_CASES a local text file with one case per line:
//
//   <save.GAM> <capture.png> [key=<c>] [click=x,y] [rclick=x,y] [hover=x,y] [star=<n>] [frame=<n>|search]
//   [ignore=x,y,w,h]...
//
// `frame=` sets the system display's rotation counter (a capture shows any value); `frame=search` tries 0..1599
// (`frames=N`: 0..N-1) and keeps the best.
//
// The steps replay in order on a fresh screen: `key=` sends a key (`s` the ship officers page, `c` the colony page,
// `x` escape), `click=` a left click, `rclick=` a right click, `hover=` moves the pointer;
// questions and popups open on top and take the next steps. Every pixel of the
// 640x480 screen is compared with the capture except the `ignore` rectangles (the mouse pointer of the capture, for
// instance).
//
// `offer=question|hired|rejected|too_expensive` compares the popup of a leader that offers to join after a turn (the
// save's pending offer) instead: only the pixels of its box, the screen under it belongs to other tests.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "held_walk.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/leader_offer_screen.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// True when the pixel lies in one of the ignored rectangles.
bool inside(const std::vector<render::Rect>& rects, render::Point p) {
    for (const render::Rect& r : rects) {
        if (r.contains(p)) {
            return true;
        }
    }
    return false;
}

// The rule groups the view reads.
struct Rules {
    sim::EconomyRules economy;
    sim::LeaderRules leaders;
    sim::TurnRules turn;
};

// The classic rules from data/rules.
Rules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto economy = sim::EconomyRules::from_rule_file(*file);
    REQUIRE(economy.has_value());
    const auto leaders = sim::LeaderRules::from_rule_file(*file);
    REQUIRE(leaders.has_value());
    const auto turn = sim::TurnRules::from_rule_file(*file);
    REQUIRE(turn.has_value());
    return {*economy, *leaders, *turn};
}

// Parses "x,y".
render::Point parse_point(const std::string& text) {
    const auto comma = text.find(',');
    return {std::stoi(text.substr(0, comma)), std::stoi(text.substr(comma + 1))};
}

// The slider of the ship page's grid. The captures with a click there and a pointer further on are drags: the button
// stayed down, so it is let go only before the next click.
constexpr render::Rect kGridSlider{608, 50, 20, 115};

// The original draws the course of a foreign fleet when the viewer's bit in the star's byte +0x38 is set or an outpost
// is there; the remake looks at the colonies (docs/re/galaxy-map.md "Movement lines"). Both are the same in every save
// the game wrote, but some captures are of edited saves with colonies and without the bits: there the lines go.
void drop_unmarked_courses(sim::LeadersView& view, const std::vector<std::uint8_t>& save, std::uint8_t viewer) {
    const auto word_at = [&](std::size_t at) { return static_cast<std::size_t>(save.at(at) | (save.at(at + 1) << 8)); };
    const auto outpost_at = [&](std::size_t star) {
        for (std::size_t c = 0; c < 250; ++c) {
            const std::size_t colony = 0x25D + c * 0x169;
            const std::size_t planet = word_at(colony + 2);
            if (save.at(colony) < 8 && save.at(colony + 6) != 0 && planet < 360 &&
                save.at(0x162E9 + planet * 0x11 + 2) == star) {
                return true;
            }
        }
        return false;
    };
    for (sim::FleetSight& f : view.fleets.icons) {
        if (f.owner != viewer && f.line_to != sim::kNoStar &&
            ((save.at(0x17AD3 + f.line_to * std::size_t{0x71} + 0x38) >> viewer) & 1) == 0 && !outpost_at(f.line_to)) {
            f.line_to = sim::kNoStar;
        }
    }
}

}  // namespace

TEST_CASE("leaders screen: the screen equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][leaders][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_LEADERS_SCREEN_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_LEADERS_SCREEN_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const Rules rules = classic_rules();
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string save_path;
        std::string capture_path;
        words >> save_path >> capture_path;
        std::vector<render::Rect> ignore;
        std::vector<ui::InputEvent> steps;
        std::string word;
        std::optional<std::uint32_t> frame;
        std::optional<std::int16_t> star;
        std::optional<ui::LeaderOfferState> offer;
        bool search = false;
        bool held = false;                   // the button is still down on the slider
        std::uint32_t search_frames = 1600;  // frames=N: how many counter values the search tries (default 1600)
        while (words >> word) {
            ui::InputEvent e;
            if (word.rfind("key=", 0) == 0) {
                const char c = word[4];
                e.type = ui::InputEvent::Type::key_down;
                if (c == 'u' || c == 'd') {
                    e.key = c == 'u' ? ui::Key::up : ui::Key::down;
                } else {
                    e.key = ui::Key::character;
                    e.character = c;
                }
                steps.push_back(e);
            } else if (word.rfind("click=", 0) == 0 || word.rfind("rclick=", 0) == 0) {
                e.type = ui::InputEvent::Type::mouse_move;
                e.pos = parse_point(word.substr(word.find('=') + 1));
                if (held) {
                    ui::InputEvent up = steps.back();
                    up.type = ui::InputEvent::Type::mouse_up;
                    up.button = ui::MouseButton::left;
                    steps.push_back(up);
                }
                steps.push_back(e);
                e.type = ui::InputEvent::Type::mouse_down;
                e.button = word[0] == 'r' ? ui::MouseButton::right : ui::MouseButton::left;
                steps.push_back(e);
                held = kGridSlider.contains(e.pos);
                if (!held) {
                    e.type = ui::InputEvent::Type::mouse_up;
                    steps.push_back(e);
                }
            } else if (word.rfind("star=", 0) == 0) {
                star = static_cast<std::int16_t>(std::stoi(word.substr(5)));
            } else if (word.rfind("offer=", 0) == 0) {
                const std::string state = word.substr(6);
                offer = state == "hired"           ? ui::LeaderOfferState::hired
                        : state == "rejected"      ? ui::LeaderOfferState::rejected
                        : state == "too_expensive" ? ui::LeaderOfferState::too_expensive
                                                   : ui::LeaderOfferState::question;
            } else if (word.rfind("frames=", 0) == 0) {
                search_frames = static_cast<std::uint32_t>(std::stoul(word.substr(7)));
            } else if (word.rfind("frame=", 0) == 0) {
                if (word.substr(6) == "search") {
                    search = true;
                } else {
                    frame = static_cast<std::uint32_t>(std::stoul(word.substr(6)));
                }
            } else if (word.rfind("hover=", 0) == 0) {
                e.type = ui::InputEvent::Type::mouse_move;
                e.pos = parse_point(word.substr(6));
                steps.push_back(e);
            } else {
                REQUIRE(word.rfind("ignore=", 0) == 0);
                std::stringstream numbers(word.substr(7));
                std::string part;
                std::vector<int> v;
                while (std::getline(numbers, part, ',')) {
                    v.push_back(std::stoi(part));
                }
                REQUIRE(v.size() == 4);
                ignore.push_back({v[0], v[1], v[2], v[3]});
            }
        }
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        auto view = save::to_leaders_view_after(*save, block->current_player, rules.turn, {}, save_path, -1,
                                                save::WaitingHeroes::listed, {});
        REQUIRE(view);
        std::ifstream raw_file(content::from_utf8(save_path), std::ios::binary);
        const std::vector<std::uint8_t> raw{std::istreambuf_iterator<char>(raw_file), {}};
        drop_unmarked_courses(*view, raw, static_cast<std::uint8_t>(block->current_player));
        auto art = ui::load_leaders_art(assets, *view, rules.leaders);
        REQUIRE(art);
        ui::ScreenStack stack;
        auto owned = std::make_unique<ui::LeadersScreen>(*view, *art);
        openmoo2::test::walk_held(*owned);
        ui::LeadersScreen& screen = *owned;  // the cases never leave it
        screen.set_original(true);
        ui::LeadersHost host;
        host.assets = &assets;
        host.preview = [&](const std::vector<sim::LeaderStep>& done) -> std::optional<sim::LeadersView> {
            auto next = save::to_leaders_view_after(*save, block->current_player, rules.turn, done, save_path, -1,
                                                    save::WaitingHeroes::listed, {});
            if (next) {
                drop_unmarked_courses(*next, raw, static_cast<std::uint8_t>(block->current_player));
            }
            return next ? std::optional<sim::LeadersView>{std::move(*next)} : std::nullopt;
        };
        screen.set_host(std::move(host));
        stack.push(std::move(owned));
        if (star) {
            screen.show_star(*star);
        }
        std::shared_ptr<const ui::LeaderOfferArt> offer_art;
        std::optional<sim::LeaderOfferView> offer_view;
        if (offer) {
            auto waiting =
                save::to_leader_offer_view(*save, block->current_player, rules.economy, rules.leaders, save_path);
            REQUIRE(waiting);
            REQUIRE(waiting->has_value());
            offer_view = std::move(**waiting);
            auto loaded =
                ui::load_leader_offer_art(assets, offer_view->row, rules.leaders, ui::LeaderOfferMode::after_turn);
            REQUIRE(loaded);
            offer_art = *loaded;
        }
        // Draws the screen, and the offer popup over it; returns the part of the canvas to compare.
        const auto draw_all = [&](ui::Surface& target) {
            stack.draw(target);  // also sets the palette
            speed_test::expect_stack_is_still(stack, target);
            if (!offer) {
                return render::Rect{0, 0, 640, 480};
            }
            ui::draw_leader_offer(target, *offer_art, offer_view->row, offer_view->kind,
                                  ui::LeaderOfferMode::after_turn, *offer, ui::leader_gift_text(assets, *offer_view));
            const render::Size box = offer_art->box->size;
            return render::Rect{320 - box.w / 2, 240 - box.h / 2, box.w, box.h};
        };
        screen.end_first_pass();
        for (const ui::InputEvent& e : steps) {
            stack.handle(e);
            // Only the slider keeps the button down: over a box the recording let it go.
            if (e.type == ui::InputEvent::Type::mouse_down && e.button == ui::MouseButton::left &&
                kGridSlider.contains(e.pos) && stack.top() != &screen) {
                ui::InputEvent up = e;
                up.type = ui::InputEvent::Type::mouse_up;
                stack.handle(up);
            }
            REQUIRE_FALSE(stack.finished());
            if (stack.top() == &screen) {
                screen.end_first_pass();  // under a box the first picture of a system stays
            }
        }
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        int equal = 0;
        int differ = 0;
        render::Point first{-1, -1};
        std::uint32_t best_frame = 0;
        const auto compare = [&](std::uint32_t f) {
            screen.set_system_frame(f);
            ui::Surface surface;
            const render::Rect compared = draw_all(surface);
            const formats::Palette pal = surface.rgb_palette();
            int eq = 0;
            int bad = 0;
            render::Point where{-1, -1};
            for (std::int32_t y = 0; y < 480; ++y) {
                for (std::int32_t x = 0; x < 640; ++x) {
                    if (inside(ignore, {x, y}) || !compared.contains({x, y})) {
                        continue;
                    }
                    const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                    const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                    if (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) {
                        ++eq;
                    } else {
                        if (bad == 0) {
                            where = {x, y};
                        }
                        ++bad;
                    }
                }
            }
            if ((differ == 0 && equal == 0) || bad < differ) {
                equal = eq;
                differ = bad;
                first = where;
                best_frame = f;
            }
        };
        if (search) {
            for (std::uint32_t f = 0; f < search_frames && !(differ == 0 && equal > 0); ++f) {
                compare(f);
            }
        } else {
            compare(frame.value_or(0));
        }
        INFO("best frame " << best_frame);
        if (const std::string dump = content::environment_variable("OPENMOO2_LEADERS_SCREEN_DUMP"); !dump.empty()) {
            // The remake's picture of the case at its best frame, for looking at the differences by eye.
            screen.set_system_frame(best_frame);
            ui::Surface shown;
            draw_all(shown);
            const formats::Palette palette = shown.rgb_palette();
            std::vector<std::uint8_t> rgb;
            for (std::int32_t y = 0; y < 480; ++y) {
                for (std::int32_t x = 0; x < 640; ++x) {
                    const formats::Rgb c = palette.colors[shown.pixels().at({x, y})];
                    rgb.insert(rgb.end(), {c.r, c.g, c.b});
                }
            }
            const auto encoded = formats::encode_png_rgb(640, 480, rgb);
            std::ofstream out(content::from_utf8(dump) / ("case" + std::to_string(checked) + ".png"), std::ios::binary);
            out.write(reinterpret_cast<const char*>(encoded.data()), static_cast<std::streamsize>(encoded.size()));
        }
        INFO(save_path << " vs " << capture_path << ": " << equal << " equal, " << differ << " differ (first at "
                       << first.x << "," << first.y << ")");
        CHECK(differ == 0);
        CHECK(equal > (offer ? 60000 : 200000));
        WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ");
        ++checked;
    }
    CHECK(checked > 0);
}
