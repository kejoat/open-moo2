// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The question of a mod (#2845) as a player meets it: behind the messages of the turn, answered with the mouse, with a
// number and by closing the box, in both languages on 640x480, 960x720 and 1280x540, which is a screen of 21:9 with
// pixels of 4x4. Needs MOO2_LBX_DIR. OPENMOO2_SCREEN_DUMP: a folder for the pictures.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/app/src/campaign_script.hpp"
#include "../../src/app/src/mod_scripts.hpp"
#include "../mods/mod_support.hpp"
#include "../test_tmp.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/choice_box.hpp"

using namespace openmoo2;
using namespace new_game_walk;
namespace fs = std::filesystem;

namespace {

constexpr std::array<render::Size, 3> kCanvases{{{640, 480}, {960, 720}, {1280, 540}}};
constexpr render::Point kTurnButton{576, 455};  // at 640x480

// Every turn a message and the question; the answers are counted: 100, 10 and 1, and 1 is the closed box.
constexpr std::string_view kScript = R"(
on("turn_start", function(event)
  act.tell(1, "hello")
  act.ask(1, event.turn < 9 and "ask" or "long", event.turn < 9 and { "take", "more", "leave", closed = "leave" }
    or { "long1", "long2", "long3", "long4", closed = "long4" })
end)
local worth = { take = 100, more = 10, leave = 1 }
on("answered", function(event)
  act.add("count", worth[event.answer] or 0)
  if event.answer == "take" then act.give_money(event.who, 200) end
end)
)";

std::string repeated(std::string_view words, std::size_t letters) {
    std::string out;
    while (out.size() < letters) {
        out += words;
    }
    out.resize(letters, 'x');
    return out;
}

// 60 letters, as many as the file of a mod may give its title; the German ones stand higher and lower.
constexpr std::string_view kLongTitle = "The great administrator of all merchants of the wandering fa";
constexpr std::string_view kLongTitel = "Der große Verwalter aller Schäfer der Übergänge nach Jütland";

test::ModFiles sample(bool long_title = false) {
    test::ModFiles files =
        test::mod_files("test.loan", "", R"("variables": [{"id": "count", "type": "counter", "max": 100000}])");
    std::erase_if(files, [](const auto& f) { return f.first == "rules/numbers.json"; });
    const std::string long_words = repeated("Mmmmm wwww lilil ", 300), long_answer = repeated("Wwww mmm ", 60);
    const std::string longest =
        std::format(R"("long": "{}", "long1": "{}", "long2": "{}", "long3": "{}", "long4": "{}")", long_words,
                    long_answer, long_answer, long_answer, long_answer);
    for (auto& [name, text] : files) {
        if (name == "text/en.json") {
            text = R"({"title": "The Loan", "hello": "The traders of the rim have sent a ship.",
"ask": "The traders of the rim offer you 200 {money} today. From the next turn on they take 25 {money} every turn, ten times. Do you take the money?",
"take": "Yes, I take the 200 {money}", "more": "Only if it is 300 {money}", "leave": "No, I owe nobody anything", )" +
                   longest + "}";
        } else if (name == "text/de.json") {
            text = R"({"title": "Der Kredit", "hello": "Die Kaufleute vom Rand haben ein Schiff geschickt.",
"ask": "Die Kaufleute vom Rand bieten dir heute 200 {money} an. Ab dem nächsten Spielzug holen sie sich zehnmal 25 {money}. Nimmst du das Geld?",
"take": "Ja, ich nehme die 200 {money}", "more": "Nur wenn es 300 {money} sind", "leave": "Nein, ich bleibe niemandem etwas schuldig", )" +
                   longest + "}";
        }
    }
    if (long_title) {
        const auto put = [&](const std::string& file, std::string_view title, std::string_view other) {
            const auto it = std::ranges::find(files, file, [](const auto& f) { return f.first; });
            REQUIRE(it != files.end());
            const std::size_t at = it->second.find(title);
            REQUIRE(at != std::string::npos);
            it->second.replace(at, title.size(), other);
        };
        put("text/en.json", "The Loan", kLongTitle);
        put("text/de.json", "Der Kredit", kLongTitel);
    }
    files.emplace_back("script/main.lua", kScript);
    return files;
}

ui::Surface shown(ui::ScreenStack& stack, render::Size canvas) {
    ui::Surface surface;
    surface.set_size(canvas);
    stack.draw(surface);
    return surface;
}

void picture(ui::ScreenStack& stack, render::Size canvas, const std::string& name) {
    const std::string folder = content::environment_variable("OPENMOO2_SCREEN_DUMP");
    if (folder.empty()) {
        return;
    }
    const ui::Surface surface = shown(stack, canvas);
    const formats::Palette palette = surface.rgb_palette();
    std::vector<std::uint8_t> rgb;
    for (const std::uint8_t i : surface.pixels().pixels()) {
        rgb.insert(rgb.end(), {palette.colors[i].r, palette.colors[i].g, palette.colors[i].b});
    }
    const auto png =
        formats::encode_png_rgb(static_cast<std::uint32_t>(canvas.w), static_cast<std::uint32_t>(canvas.h), rgb);
    std::ofstream(fs::path{folder} / (name + ".png"), std::ios::binary)
        .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
}

// How many pixels of the outermost lines of the screen the box has changed.
std::size_t touched_edges(const ui::Surface& with, const ui::Surface& without, render::Size canvas) {
    const auto a = with.pixels().pixels(), b = without.pixels().pixels();
    std::size_t out = 0;
    for (std::int32_t y = 0; y < canvas.h; ++y) {
        for (std::int32_t x = 0; x < canvas.w; ++x) {
            const bool edge = x == 0 || y == 0 || x + 1 == canvas.w || y + 1 == canvas.h;
            const auto at = static_cast<std::size_t>(y * canvas.w + x);
            out += edge && a[at] != b[at] ? 1U : 0U;
        }
    }
    return out;
}

// The letters of the program's own word in the colours that are on the screen: without a colour, and far from the dark
// box as well as from the green letters of the mod.
template <class Game>
void check_note_letters(Game& on, render::Size canvas) {
    const auto art = ui::load_notice_box_art(*on.s.assets);
    REQUIRE(art.has_value());
    const ui::Surface surface = shown(on.stack, canvas);
    const ui::LetterRamp text = ui::notice_text_ramp(**art, surface, ui::kNoticeTextBaseMap);
    const ui::LetterRamp note = ui::note_letters(surface, text);
    int brightest = 0;
    for (std::size_t i = 0; i < note.size(); ++i) {
        const formats::Vga6 n = surface.palette()[note[i]], t = surface.palette()[text[i]];
        CAPTURE(i, int{n.r}, int{n.g}, int{n.b}, int{t.r}, int{t.g}, int{t.b});
        CHECK(std::max({n.r, n.g, n.b}) - std::min({n.r, n.g, n.b}) <= 6);
        CHECK(n.r + n.g + n.b >= t.r + t.g + t.b);
        brightest = std::max(brightest, int{std::min({n.r, n.g, n.b})});
    }
    CHECK(brightest >= 36);
}

// A new game with the mod, on the screens of the program.
struct OnMap {
    fs::path root = test::unique_root("openmoo2-mod-question");
    Menu game;
    app::Session& s = game.session;
    ui::ScreenStack& stack = game.stack;

    explicit OnMap(const std::string& dir, bool long_title = false) : game(dir, save::SidecarMode::modern) {
        game.options.mods_dir = (root / "mods").string();
        test::write_mod(root / "mods" / "loan.ommod", sample(long_title));
        for (const app::ModFile& f : app::look_at_mods(game.options, s).files) {
            s.mods.push_back(f.id() + ":" + f.digits());
            app::allow_script_mark(s, mods::script_mark(*f.read.mod), false);
        }
        s.comforts.screen_keys = true;  // as in a real game of the Remake
        press(stack, ui::Key::character, 'n');
        click(stack, {480, 403});
        REQUIRE(stack.top()->name() == "rules");
        press(stack, ui::Key::enter);
        click(stack, {400, 158});
        press(stack, ui::Key::enter);
        click(stack, {140, 180});
        REQUIRE(s.save != nullptr);  // the name of the home star is asked behind the messages and the question
    }
    OnMap(const OnMap&) = delete;
    OnMap& operator=(const OnMap&) = delete;
    ~OnMap() {
        std::error_code gone;
        fs::remove_all(root, gone);
    }
    [[nodiscard]] const ui::ChoiceBoxScreen* box() { return dynamic_cast<const ui::ChoiceBoxScreen*>(stack.top()); }
    // Reads what comes before the question, and says how many boxes that were.
    int until_asked() {
        int read = 0;
        for (; read < 20 && box() == nullptr; ++read) {
            CAPTURE(stack.top()->name());
            REQUIRE(stack.top()->name() != "galaxy-map");
            CHECK(app::mod_asks(s));
            press(stack, ui::Key::escape);
        }
        REQUIRE(box() != nullptr);
        return read;
    }
    [[nodiscard]] std::int64_t count() const { return s.mod_scripts->front().values.front(); }
    void turn() {
        for (int n = 0; n < 20 && stack.top()->name() != "galaxy-map"; ++n) {
            for (std::int32_t y = 60; y < 420 && stack.top()->name() == "research-advisor"; y += 12) {
                click(stack, {230, y});  // somewhere on it is a field to choose
            }
            if (stack.top()->name() != "galaxy-map") {
                press(stack, ui::Key::escape);
            }
        }
        REQUIRE(stack.top()->name() == "galaxy-map");
        const std::int64_t stardate = s.save->header.stardate_x10;
        for (int n = 0; n < 3 && s.save->header.stardate_x10 == stardate; ++n) {
            click(stack, kTurnButton);
        }
        REQUIRE(s.save->header.stardate_x10 != stardate);
    }
};

}  // namespace

TEST_CASE("question of a mod: asked behind the messages and answered in every way (needs MOO2_LBX_DIR)",
          "[app][mods][script][ask][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    OnMap on(dir);
    int read = 0;
    // Before the first turn, with a click on the first answer. A click that came too early was not meant for it.
    read = on.until_asked();
    CHECK(read >= 1);  // the message of the mod
    REQUIRE(on.box()->option_rect(0));
    const render::Rect first = *on.box()->option_rect(0);
    click(on.stack, {first.x + 30, first.y + first.h / 2});
    CHECK_FALSE(app::mod_asks(on.s));
    CHECK(on.s.journal.back().ends_with("mod-answer 0 0 1 0"));
    on.turn();
    CHECK(on.count() == 100);
    // With its number.
    read = on.until_asked();
    CHECK(read >= 1);                          // the message of the mod
    press(on.stack, ui::Key::character, '4');  // there is no such answer
    REQUIRE(on.box() != nullptr);
    press(on.stack, ui::Key::character, '2');
    CHECK_FALSE(app::mod_asks(on.s));
    on.turn();
    CHECK(on.count() == 110);
    // Closed.
    read = on.until_asked();
    CHECK(read >= 1);  // the message of the mod
    press(on.stack, ui::Key::escape);
    CHECK_FALSE(app::mod_asks(on.s));
    CHECK(on.s.journal.back().ends_with("mod-answer 0 0 3 2"));
    on.turn();
    CHECK(on.count() == 111);
    CHECK(app::mod_asks(on.s));
}

// Saved while the question of the first turn is open and loaded on another PC: first the question about the script,
// then that of the mod, then the name of the home star. It was forgotten behind a yes.
TEST_CASE("question of a mod: saved in the first turn and loaded where its script is new (needs MOO2_LBX_DIR)",
          "[app][mods][script][ask][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool allowed : {true, false}) {
        INFO("he says " << (allowed ? "yes" : "no"));
        OnMap on(dir);
        on.s.save_dir = on.root / "saves";
        (void)on.until_asked();
        REQUIRE(app::save_to_slot(on.s, 3, "first").empty());
        on.s.scripts_allowed.clear();
        on.s.options.allowed_scripts.clear();
        auto first = app::load_into_session(on.game.options, on.s, app::game_save_path(on.s, on.s.save_dir, "SAVE3"));
        INFO((first ? std::string{} : first.error()));
        REQUIRE(first.has_value());
        ui::ScreenStack stack;
        stack.push(std::move(*first));
        settle(stack);
        CHECK(app::mod_question_waits(on.s));
        press(stack, ui::Key::character, allowed ? 'y' : 'n');
        CHECK_FALSE(app::mod_question_waits(on.s));
        const auto* box = dynamic_cast<const ui::ChoiceBoxScreen*>(stack.top());
        CHECK((box != nullptr) == allowed);
        CHECK(app::mod_asks(on.s) == allowed);
        if (allowed) {
            press(stack, ui::Key::character, '1');
            CHECK_FALSE(app::mod_asks(on.s));
        }
        CHECK(stack.top()->name() == "home-star-prompt");  // its name is asked behind both
    }
}

TEST_CASE("question of a mod: its box on every screen, in both languages (needs MOO2_LBX_DIR)",
          "[app][mods][script][ask][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    OnMap on(dir);
    on.until_asked();
    const auto asks = on.s.mod_scripts;
    press(on.stack, ui::Key::escape);
    for (int n = 0; n < 20 && on.stack.top()->name() != "galaxy-map"; ++n) {
        press(on.stack, ui::Key::escape);
    }
    REQUIRE(on.stack.top()->name() == "galaxy-map");
    for (const bool longest : {false, true}) {
        auto scripts = std::make_shared<mods::GameScripts>(*asks);
        if (longest) {
            (*scripts)[0].asked->text = "long";
            (*scripts)[0].asked->answers = {"long1", "long2", "long3", "long4"};
            (*scripts)[0].asked->closed = 3;
        }
        for (const Language language : {Language::english, Language::german}) {
            on.s.language = language;
            for (const render::Size canvas : kCanvases) {
                const std::string name = std::format("mod-question{}-{}x{}-{}", longest ? "-long" : "", canvas.w,
                                                     canvas.h, language == Language::german ? "de" : "en");
                CAPTURE(name);
                on.stack.set_canvas(canvas);
                settle(on.stack);
                const ui::Surface map = shown(on.stack, canvas);
                on.s.mod_scripts = scripts;
                ui::Transition next = app::mod_question_box(on.s);
                REQUIRE(next.kind == ui::Transition::Kind::push);
                on.stack.push(std::move(next.next));
                settle(on.stack);
                const ui::ChoiceBoxScreen* box = on.box();
                REQUIRE(box != nullptr);
                CHECK(box->words().title == (language == Language::german ? "Mod \"Der Kredit\"" : "Mod \"The Loan\""));
                CHECK(box->pages().size() == (longest ? 2U : 1U));
                // What closing means: below the answers, with several pages on the first one, which can be closed, too.
                const std::string closing =
                    language == Language::german ? "dieses Fenster, z" : "(If you close this box, answer";
                const ui::ChoicePage& first = box->pages().front();
                REQUIRE(first.size() > 4);
                const std::size_t at = longest ? 0 : first.size() - 2;
                CHECK(first[at].text.find(closing) != std::string::npos);
                CHECK(first[at + 1].text.find(language == Language::german ? ": X auf der Karte.)"
                                                                           : ": X on the map.)") != std::string::npos);
                CHECK(std::ranges::count_if(first, &ui::ChoiceLine::note) == 2);
                CHECK(first[at].note);
                CHECK(first[at + 1].note);
                check_note_letters(on, canvas);
                for (std::size_t page = 0; page < box->pages().size(); ++page) {
                    CHECK(touched_edges(shown(on.stack, canvas), map, canvas) == 0);
                    picture(on.stack, canvas, name + (page > 0 ? std::format("-{}", page + 1) : std::string{}));
                    press(on.stack, ui::Key::page_down);
                }
                while (on.box() != nullptr && app::mod_asks(on.s)) {
                    press(on.stack, ui::Key::escape);
                }
                CHECK(on.s.mod_scripts->front().asked->given == (*scripts)[0].asked->closed);
                REQUIRE(on.stack.top()->name() == "galaxy-map");
            }
        }
    }
}

TEST_CASE(
    "question of a mod: a title of every length stays inside the frame and can be read (#3037, needs MOO2_LBX_DIR)",
    "[app][mods][script][ask][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    OnMap on(dir, true);
    on.until_asked();
    const auto asks = on.s.mod_scripts;
    for (int n = 0; n < 20 && on.stack.top()->name() != "galaxy-map"; ++n) {
        press(on.stack, ui::Key::escape);
    }
    REQUIRE(on.stack.top()->name() == "galaxy-map");
    const auto art = ui::load_notice_box_art(*on.s.assets);
    const auto fonts = on.s.assets->fonts();
    REQUIRE((art.has_value() && fonts.has_value()));
    for (const Language language : {Language::english, Language::german}) {
        on.s.language = language;
        const bool de = language == Language::german;
        for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 960}}) {
            CAPTURE(canvas.w, de);
            on.stack.set_canvas(canvas);
            settle(on.stack);
            // The whole title stands in the box of the program.
            on.s.mod_scripts = asks;
            ui::Transition next = app::mod_question_box(on.s);
            REQUIRE(next.kind == ui::Transition::Kind::push);
            on.stack.push(std::move(next.next));
            settle(on.stack);
            REQUIRE(on.box() != nullptr);
            CHECK(on.box()->words().title ==
                  render::utf8_to_font_text(std::format("Mod \"{}\"", de ? kLongTitel : kLongTitle)));
            picture(on.stack, canvas, std::format("mod-question-title-{}-{}", canvas.w, de ? "de" : "en"));
            ui::ChoiceBoxScreen::Words words = on.box()->words();
            const std::vector<ui::ChoiceOption> options = on.box()->options();
            press(on.stack, ui::Key::escape);
            REQUIRE(on.stack.top()->name() == "galaxy-map");
            // Every length of it: what the title paints, against the same box without one.
            const std::string whole = words.title;
            const auto drawn = [&](const std::string& title) {
                words.title = title;
                ui::ChoiceBoxScreen box(*art, *fonts, words, options, {});
                ui::Surface surface = shown(on.stack, canvas);
                box.draw(surface);
                return std::pair{std::move(surface), *box.option_rect(0)};
            };
            const auto [empty, field] = drawn("");
            const std::int32_t left = field.x - 14 + 20;  // where the text below it stands
            for (std::size_t letters = 1; letters <= whole.size(); ++letters) {
                CAPTURE(letters);
                const ui::Surface with = drawn(ui::fitting_box_title(**fonts, whole.substr(0, letters))).first;
                int brightest = 0;
                std::size_t wrong = 0;
                for (std::int32_t y = 0; y < canvas.h; ++y) {
                    for (std::int32_t x = 0; x < canvas.w; ++x) {
                        if (with.pixels().at({x, y}) == empty.pixels().at({x, y})) {
                            continue;
                        }
                        wrong += x < left - 1 || x > left + ui::kNoticeTextWidth || y >= field.y ? 1U : 0U;
                        brightest = std::max(brightest, int{with.palette()[with.pixels().at({x, y})].g});
                    }
                }
                CHECK(wrong == 0);
                CHECK(brightest >= 30);  // of 63: the letters of the text below it have 37
            }
        }
    }
}
