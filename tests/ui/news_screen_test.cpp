// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The news studio (docs/re/turn-reports.md section 2): its pages and the studio's animation, and a data-gated
// comparison with DOSBox captures of the original (owner's PC only). The latter runs when MOO2_LBX_DIR names the data
// folder and OPENMOO2_NEWS_CASES a local text file with one case per line:
//
//   <capture.png> kind=<k> page=<0|1> frame=<n|any> text=<words joined with '_'> [names=a,b,...] [before=text|text|...]
//   [ignore=x,y,w,h]...
//
// `names`: the ranking behind the headline (kind 31), the best first.
// `before`: the texts of all pages shown before this one: the picture is then Classic's, with what is left of the first
// page (#1653), and `page` does not count.
// `frame=any` tries every picture of the studio and takes the best one (the capture's instant is not known). The texts
// are the player's data and stay in the local case file.
#include "openmoo2/ui/news_screen.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>

#include "click_parts.hpp"
#include "lost_press.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// Input events for the screen under test.
ui::InputEvent click() {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    return e;
}

// News art with two made-up stories.
std::shared_ptr<ui::NewsArt> two_stories() {
    auto art = std::make_shared<ui::NewsArt>();
    art->frames.resize(4);
    art->stories = {{6, "a", "b"}, {9, "c", "d"}};
    return art;
}

}  // namespace

TEST_CASE("news: a click goes through an opening line and a story per event", "[ui][news][settings-switches]") {
    ui::NewsScreen screen(two_stories(), true);
    CHECK(screen.click_sound({320, 240}) == ui::ClickSound::none);  // recorded in the original (#1402)
    CHECK_FALSE(screen.state().bare);
    for (std::size_t page = 1; page < 4; ++page) {
        CHECK(screen.handle(click()).kind == ui::Transition::Kind::stay);
        CHECK(screen.state().page == page);
        CHECK(screen.state().bare);  // the studio alone until the next picture
        for (int t = 0; t < 7; ++t) {
            (void)screen.tick();
        }
        CHECK_FALSE(screen.state().bare);
    }
    const ui::Transition end = screen.handle(click());
    CHECK(end.kind == ui::Transition::Kind::pop);
    CHECK(end.fade_out);  // the studio fades out and the map in (#235)
    CHECK(end.fade_in);
}

TEST_CASE("news: Classic sees a click only while the button is down at a picture of the studio", "[ui][news]") {
    ui::InputEvent up = click();
    up.type = ui::InputEvent::Type::mouse_up;
    const auto wait = [](ui::NewsScreen& screen, int ticks) {
        for (int t = 0; t < ticks; ++t) {
            CHECK(screen.tick().kind == ui::Transition::Kind::stay);
        }
    };
    ui::NewsScreen screen(two_stories(), true);
    screen.set_original_clicks(true);
    // The pictures come with ticks 7, 14, 20, 27, 33 ...: a click of 3 ticks between two of them is lost.
    wait(screen, 1);
    (void)screen.handle(click());
    wait(screen, 3);
    CHECK(screen.handle(up).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().page == 0);
    // The same click over a picture counts, when the button is let go.
    wait(screen, 2);
    (void)screen.handle(click());
    wait(screen, 3);
    CHECK(screen.state().page == 0);
    (void)screen.handle(up);
    CHECK(screen.state().page == 1);
    // Seven ticks (117 ms) are always enough; the page waits for the release, however long it takes.
    for (std::size_t page = 2; page < 4; ++page) {
        (void)screen.handle(click());
        wait(screen, page == 2 ? 7 : 100);
        CHECK(screen.state().page == page - 1);
        (void)screen.handle(up);
        CHECK(screen.state().page == page);
    }
    // A press and a release at once is never seen. Enter always counts; other keys do nothing.
    (void)screen.handle(click());
    CHECK(screen.handle(up).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().page == 3);
    ui::InputEvent key;
    key.type = ui::InputEvent::Type::key_down;
    key.key = ui::Key::enter;
    CHECK(screen.original_key_use(key) == ui::Screen::KeyUse::own);
    key.key = ui::Key::escape;
    CHECK(screen.original_key_use(key) == ui::Screen::KeyUse::nothing);
    CHECK(screen.handle(key).kind == ui::Transition::Kind::stay);
    key.key = ui::Key::enter;
    CHECK(screen.handle(key).kind == ui::Transition::Kind::pop);
}

TEST_CASE("news: the Remake turns the page at the press, however short, and with every key", "[ui][news]") {
    ui::NewsScreen screen(two_stories(), true);
    ui::InputEvent up = click();
    up.type = ui::InputEvent::Type::mouse_up;
    (void)screen.handle(click());
    CHECK(screen.state().page == 1);
    (void)screen.handle(up);
    CHECK(screen.state().page == 1);
    ui::InputEvent key;
    key.type = ui::InputEvent::Type::key_down;
    key.key = ui::Key::escape;
    (void)screen.handle(key);
    CHECK(screen.state().page == 2);
}

TEST_CASE("news: the studio moves at 9.1 pictures a second, not with the animations off",
          "[ui][news][settings-switches]") {
    for (const bool animated : {true, false}) {
        ui::NewsScreen screen(two_stories(), animated);
        std::vector<std::size_t> seen{0};
        for (int t = 0; t < 60; ++t) {
            (void)screen.tick();
            if (screen.state().frame != seen.back()) {
                seen.push_back(screen.state().frame);
            }
        }
        // The first picture is shown once, then the others repeat.
        CHECK(seen ==
              (animated ? std::vector<std::size_t>{0, 1, 2, 3, 1, 2, 3, 1, 2, 3} : std::vector<std::size_t>{0}));
    }
}

// The original's studio names its last picture as the one to go on with: that means from the beginning (#2407).
TEST_CASE("news: the studio goes on after its last picture, until the news are over", "[ui][news]") {
    auto art = std::make_shared<ui::NewsArt>(*two_stories());
    art->loop = art->frames.size() - 1;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        ui::NewsScreen screen(art, true);
        screen.set_original_clicks(classic);
        std::vector<std::size_t> seen{0};
        for (int t = 0; t < 70; ++t) {
            (void)screen.tick();
            if (screen.state().frame != seen.back()) {
                seen.push_back(screen.state().frame);
            }
        }
        seen.resize(std::min<std::size_t>(seen.size(), 10));
        CHECK(seen == std::vector<std::size_t>{0, 1, 2, 3, 1, 2, 3, 1, 2, 3});
    }
}

TEST_CASE("news: a ranking is one text of a headline and lines of three names", "[ui][news]") {
    const std::vector<std::string> names{"Aa", "Bb", "Cc", "Dd"};
    const std::string text = ui::with_ranking("Best:", names);
    CHECK(text == "Best:\n\t1. Aa\t2. Bb\t3. Cc\n\t4. Dd");
    const ui::RankedText parts = ui::ranked_text(text);
    CHECK(parts.headline == "Best:");
    CHECK(parts.rows == std::vector<std::vector<std::string>>{{"1. Aa", "2. Bb", "3. Cc"}, {"4. Dd"}});
    // Every other story is all headline, also one of two lines.
    CHECK(ui::with_ranking("Best:", {}) == "Best:");
    CHECK(ui::ranked_text("One.\nTwo.").headline == "One.\nTwo.");
    CHECK(ui::ranked_text("One.\nTwo.").rows.empty());
    CHECK(ui::ranked_text("").headline.empty());
    CHECK(ui::ranked_text("A\n\t").rows == std::vector<std::vector<std::string>>{{""}});  // a damaged save
}

TEST_CASE("news: the Remake cuts a name that would run into the next column", "[ui][news]") {
    render::FontSet fonts;
    for (render::FontFace& face : fonts.faces) {
        face.height = 13;
        face.hspace = 1;
        face.vspace = 2;
        face.advance.fill(8);
    }
    render::TextStyle style;
    style.font = 4;
    const auto wide = [&](std::string_view s) { return render::text_width(fonts, style, s); };
    const ui::RankedText text = ui::ranked_text(ui::with_ranking("H", std::vector<std::string>{std::string(20, 'W')}));
    REQUIRE(wide(text.rows[0][0]) > ui::kRankingStep);
    const std::string cut = ui::ranking_cell(fonts, style, text.rows[0][0]);
    CHECK(wide(cut) < ui::kRankingStep);
    CHECK(cut.starts_with("1. WWW"));
    CHECK(cut.ends_with("W."));
    CHECK(ui::ranking_cell(fonts, style, "1. Aa") == "1. Aa");
}

TEST_CASE("news: Classic draws the outline above the text on the first page alone, the Remake on every one (#1653)",
          "[ui][news]") {
    // Letters that are filled boxes in a font of the original's height.
    auto fonts = std::make_shared<render::FontSet>();
    for (render::FontFace& face : fonts->faces) {
        face.height = 13;
        face.hspace = 1;
        face.vspace = 4;
        face.advance.fill(7);
        for (std::int16_t y = 0; y < 13; ++y) {
            for (std::int16_t x = 0; x < 7; ++x) {
                face.glyphs['W'].push_back({x, y, 1});
            }
        }
    }
    auto art = std::make_shared<ui::NewsArt>();
    art->fonts = fonts;
    constexpr std::uint8_t kStudio = 9;
    render::Sprite studio;
    studio.size = ui::kScreenSize;
    studio.coding = render::Sprite::Coding::raw;
    studio.bytes.assign(std::size_t{640} * 480, kStudio);
    art->frames = {std::make_shared<const render::Sprite>(std::move(studio))};
    art->stories = {{6, "WWWWWWWWWW", "WWWW"}, {9, "WW", "WWWWWW\nWWWWWW\nWWWWWW"}};
    constexpr std::int32_t kOneRow = 436;     // the row above a text of one line
    constexpr std::int32_t kThreeRows = 421;  // ... and of three
    const auto marks = [&](std::size_t page, bool classic, std::int32_t row) {
        ui::Surface surface;
        surface.fill(kStudio);
        if (classic) {
            ui::draw_news_rest(surface, *art, page + 1);
        }
        ui::draw_news_page(surface, *art, page, false, !classic);
        std::vector<std::int32_t> out;
        for (std::int32_t x = 0; x < surface.width(); ++x) {
            if (surface.pixels().at({x, row}) != kStudio) {
                out.push_back(x);
            }
        }
        return out;
    };
    const auto first = marks(0, false, kOneRow);
    REQUIRE_FALSE(first.empty());
    CHECK(marks(0, true, kOneRow) == first);
    for (const std::size_t page : {1U, 2U}) {
        CAPTURE(page);
        CHECK(marks(page, true, kOneRow) == first);  // the row of the first page stays
        const auto own = marks(page, false, kOneRow);
        CHECK_FALSE(own.empty());
        CHECK(own.size() < first.size());
    }
    // A longer text covers the old row as far as it reaches; above it nothing is drawn.
    CHECK_FALSE(marks(3, false, kThreeRows).empty());
    CHECK(marks(3, true, kThreeRows).empty());
    const auto beside = marks(3, true, kOneRow);
    const auto own = marks(3, false, kOneRow);
    REQUIRE_FALSE(beside.empty());
    CHECK(beside.back() == first.back());
    CHECK((own.empty() || own.back() < first.back()));

    // The screen itself, one page further, in both modes.
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        ui::NewsScreen screen(art, false);
        screen.set_original_clicks(classic);
        ui::InputEvent press = click();
        (void)screen.handle(press);
        for (int n = 0; classic && n < 8; ++n) {
            (void)screen.tick();
        }
        press.type = ui::InputEvent::Type::mouse_up;
        (void)screen.handle(press);
        REQUIRE(screen.state().page == 1);
        ui::Surface surface;
        const auto row = [&] {
            screen.draw(surface);
            std::size_t n = 0;
            for (std::int32_t x = 0; x < surface.width(); ++x) {
                n += surface.pixels().at({x, kOneRow}) != kStudio ? 1U : 0U;
            }
            return n;
        };
        REQUIRE(screen.state().bare);
        CHECK(row() == (classic ? first.size() : 0U));  // before the text comes
        for (int n = 0; n < 8; ++n) {
            (void)screen.tick();
        }
        REQUIRE_FALSE(screen.state().bare);
        CHECK(row() == marks(1, classic, kOneRow).size());
    }
}

TEST_CASE("news: the studio equals DOSBox captures of the original (needs MOO2_LBX_DIR)", "[ui][news][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_NEWS_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_NEWS_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string capture_path;
        words >> capture_path;
        std::map<std::string, std::string> opt;
        std::vector<render::Rect> ignore;
        std::string word;
        while (words >> word) {
            const auto eq = word.find('=');
            REQUIRE(eq != std::string::npos);
            if (word.substr(0, eq) == "ignore") {
                std::stringstream numbers(word.substr(eq + 1));
                render::Rect r;
                char comma = 0;
                numbers >> r.x >> comma >> r.y >> comma >> r.w >> comma >> r.h;
                REQUIRE(numbers);
                ignore.push_back(r);
            } else {
                opt[word.substr(0, eq)] = word.substr(eq + 1);
            }
        }
        std::string text = opt["text"];
        std::ranges::replace(text, '_', ' ');
        std::vector<std::string> names;
        std::stringstream listed(opt["names"]);
        for (std::string name; std::getline(listed, name, ',');) {
            names.push_back(name);
        }
        text = ui::with_ranking(text, names);
        std::vector<std::string> pages;
        std::stringstream earlier(opt["before"]);
        for (std::string page; std::getline(earlier, page, '|');) {
            std::ranges::replace(page, '_', ' ');
            pages.push_back(page);
        }
        const bool classic = !pages.empty();
        const std::size_t shown = classic ? pages.size() : static_cast<std::size_t>(std::stoi(opt["page"]));
        pages.insert(pages.end(), 2, text);  // a story has two pages: the last one is filled up
        std::vector<ui::NewsStory> stories;
        for (std::size_t k = 0; k + 1 < pages.size(); k += 2) {
            stories.push_back({std::stoi(opt["kind"]), pages[k], pages[k + 1]});
        }
        const auto art = ui::load_news_art(assets, stories);
        if (!art) {
            WARN(art.error());
        }
        REQUIRE(art);
        std::ifstream in(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
        const auto png = formats::decode_png(bytes);
        REQUIRE(png);
        const bool any = opt["frame"] == "any";
        const std::size_t first = any ? 0 : static_cast<std::size_t>(std::stoi(opt["frame"]));
        const std::size_t last = any ? (*art)->frames.size() - 1 : first;
        int best = -1;
        std::size_t best_frame = 0;
        std::string where;
        for (std::size_t f = first; f <= last; ++f) {
            ui::Surface surface;
            surface.apply(*(*art)->palette);
            for (std::size_t k = 0; k <= f; ++k) {  // every picture over the one before
                render::draw_sprite(surface.pixels(), *(*art)->frames[k], {0, 0}, nullptr);
            }
            if (classic) {
                ui::draw_news_rest(surface, **art, shown + 1);
            }
            ui::draw_news_page(surface, **art, shown, false, !classic);
            const formats::Palette pal = surface.rgb_palette();
            std::vector<std::uint8_t> ours;
            int differ = 0;
            std::string at_first;
            for (std::int32_t y = 0; y < 480; ++y) {
                for (std::int32_t x = 0; x < 640; ++x) {
                    const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                    ours.insert(ours.end(), {c.r, c.g, c.b});
                    if (std::ranges::any_of(ignore, [&](const render::Rect& r) { return r.contains({x, y}); })) {
                        continue;
                    }
                    const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                    if (png->rgb[at] != c.r || png->rgb[at + 1] != c.g || png->rgb[at + 2] != c.b) {
                        if (differ++ == 0) {
                            at_first = std::to_string(x) + "," + std::to_string(y);
                        }
                    }
                }
            }
            if (const std::string dump = content::environment_variable("OPENMOO2_NEWS_DUMP");
                !dump.empty() && (best < 0 || differ < best)) {
                // Our picture beside the capture's name, for looking at differences (local).
                const auto out = formats::encode_png_rgb(640, 480, ours);
                std::ofstream file(
                    content::from_utf8(dump) / (content::from_utf8(capture_path).stem().string() + "-ours.png"),
                    std::ios::binary);
                file.write(reinterpret_cast<const char*>(out.data()),  // NOLINT
                           static_cast<std::streamsize>(out.size()));
            }
            if (best < 0 || differ < best) {
                best = differ;
                best_frame = f;
                where = at_first;
            }
        }
        INFO(capture_path << ": picture " << best_frame << ", " << best << " pixels differ, first at " << where);
        CHECK(best == 0);
        ++checked;
    }
    CHECK(checked > 0);
}

TEST_CASE("news studio: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][news][speed]") {
    speed_test::check_screen_speed([] { return std::make_unique<ui::NewsScreen>(two_stories(), true); });
}

TEST_CASE("news: quick clicks after a turn turn a page each, only those before the first look are lost (#1504)",
          "[ui][news][screens]") {
    struct Base final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "base"; }
        ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
        void draw(ui::Surface& s) override { s.fill(1); }
    };
    for (const int pause : {1, 3, 6, 10}) {  // 60 to 6 clicks a second
        INFO("a click every " << pause << " ticks");
        ui::ScreenStack stack;
        stack.push(std::make_unique<Base>());
        stack.rest_window();
        auto news = std::make_unique<ui::NewsScreen>(two_stories(), true);
        ui::NewsScreen& screen = *news;
        stack.push(std::move(news));
        ui::InputEvent up = click();
        up.type = ui::InputEvent::Type::mouse_up;
        int lost = 0;
        for (int at = 0; at < ui::kMarkRestTicks; at += pause) {
            stack.handle(click());
            stack.handle(up);
            ++lost;
            for (int t = 0; t < pause; ++t) {
                stack.tick();
            }
        }
        CHECK(lost > 0);
        CHECK(screen.state().page == 0);
        for (std::size_t page = 1; page < 4; ++page) {
            stack.handle(click());
            stack.handle(up);
            CHECK(screen.state().page == page);
            for (int t = 0; t < pause; ++t) {
                stack.tick();
            }
        }
    }
}

TEST_CASE("lost press: news (#1507)", "[ui][lost-press]") {
    for (const bool original : {false, true}) {
        INFO("original clicks " << original);
        lost_press::check<ui::NewsScreen>([original] {
            auto out = std::make_unique<ui::NewsScreen>(two_stories(), true);
            out->set_original_clicks(original);
            return out;
        });
    }
}

// The studio sees the button while it is down and turns the page when it is let go (#2437).
TEST_CASE("news: Classic turns the page when the button is let go", "[ui][news][classic][clicks]") {
    ui::ScreenStack stack;
    stack.set_original_keys([] { return true; });
    auto made = std::make_unique<ui::NewsScreen>(two_stories(), true);
    made->set_original_clicks(true);
    const ui::NewsScreen& news = *made;
    stack.push(std::move(made));
    const auto wait = [&stack] {
        for (int t = 0; t < 30; ++t) {
            stack.tick();
        }
    };
    wait();
    test::mouse_part(stack, test::MouseType::mouse_down, {300, 200});
    wait();
    CHECK(news.state().page == 0);
    test::mouse_part(stack, test::MouseType::mouse_up, {300, 200});
    CHECK(news.state().page == 1);
}
