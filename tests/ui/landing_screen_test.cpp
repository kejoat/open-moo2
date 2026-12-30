// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The landing scene (issue #205, docs/re/colonise-question.md "The landing scene") without game data: the frame clock,
// the sounds, the end by click with the star name prompt as an overlay; plus the colour search's start rule and
// the text ramp table of the boxes found with it. The pictures are compared with captures in landing_data_test.cpp.
#include "openmoo2/ui/landing_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <vector>

#include "click_parts.hpp"
#include "field_stack.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/new_game_screens.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

namespace {

// Landing art with a number of landers but no pictures.
std::shared_ptr<LandingArt> art_with_frames(std::size_t count) {
    auto art = std::make_shared<LandingArt>();
    art->landers.resize(count);  // no pictures: the clock and the flow only
    art->loop_frame = count - 1;
    return art;
}

// A popup that closes itself on any key.
class Closing final : public Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "closing"; }
    Transition handle(const InputEvent& event) override {
        return event.type == InputEvent::Type::key_down ? Transition::pop() : Transition::stay();
    }
    void draw(Surface& /*surface*/) override {}
};

// Input events for the screen under test.
InputEvent click() {
    InputEvent e;
    e.type = InputEvent::Type::mouse_down;
    e.button = MouseButton::left;
    e.pos = {320, 240};
    return e;
}

// Input events for the screen under test.
InputEvent key() {
    InputEvent e;
    e.type = InputEvent::Type::key_down;
    e.key = Key::enter;
    return e;
}

}  // namespace

TEST_CASE("landing scene: one lander frame per timer tick of the original, held at the loop frame", "[ui][landing]") {
    const auto art = art_with_frames(73);
    CHECK(landing_frame_at(*art, 0) == 0);
    CHECK(landing_frame_at(*art, 3) == 0);
    CHECK(landing_frame_at(*art, 4) == 1);  // 4 screen ticks = 0.067 s > one 18.2 Hz tick
    CHECK(landing_frame_at(*art, 60) == 18);
    CHECK(landing_frame_at(*art, 237) == 71);
    CHECK(landing_frame_at(*art, 238) == 72);  // the last frame after about four seconds
    CHECK(landing_frame_at(*art, 100000) == 72);
    const auto empty = art_with_frames(1);
    empty->landers.clear();
    CHECK(landing_frame_at(*empty, 500) == 0);
}

TEST_CASE("landing scene: the landers' sounds at the original's frames", "[ui][landing]") {
    using Kind = audio::EffectOrder::Kind;
    const audio::EffectOrder descent{.effect = audio::Effect::colony_landing};
    const audio::EffectOrder touchdown{.effect = audio::Effect::colony_touchdown};
    const audio::EffectOrder descent_ends{.effect = audio::Effect::colony_landing, .kind = Kind::fade};
    std::vector<audio::EffectOrder> heard;
    LandingScreen screen(art_with_frames(73), {}, nullptr, nullptr,
                         [&](const audio::EffectOrder& order) { heard.push_back(order); });
    REQUIRE(heard == std::vector{descent});
    for (int t = 0; t < 400; ++t) {
        (void)screen.tick();
    }
    CHECK(screen.frame() == 72);
    // The noise of a lander ends as it touches down.
    CHECK(heard == std::vector{descent, descent, descent_ends, touchdown, descent_ends, touchdown});
}

TEST_CASE("landing scene: a click fades the noise of the landers (#1912)", "[ui][landing]") {
    using Kind = audio::EffectOrder::Kind;
    std::vector<audio::EffectOrder> heard;
    LandingScreen screen(art_with_frames(73), {}, nullptr, nullptr,
                         [&](const audio::EffectOrder& order) { heard.push_back(order); });
    for (int t = 0; t < 10; ++t) {
        (void)screen.tick();
    }
    heard.clear();
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    (void)screen.handle(click);
    const audio::EffectOrder descent_ends{.effect = audio::Effect::colony_landing, .kind = Kind::fade};
    const audio::EffectOrder touchdown_ends{.effect = audio::Effect::colony_touchdown, .kind = Kind::fade};
    CHECK(heard == std::vector{descent_ends, descent_ends, touchdown_ends, touchdown_ends});
    (void)screen.handle(click);  // only once
    CHECK(heard.size() == 4);
}

TEST_CASE("landing scene: a click ends it; a pushed prompt stays over the still scene until it closes",
          "[ui][landing]") {
    int done = 0;
    int after = 0;
    LandingScreen screen(
        art_with_frames(73), {},
        [&]() {
            ++done;
            return Transition::push(std::make_unique<Closing>());
        },
        [&]() {
            ++after;
            return Transition::replace(std::make_unique<Closing>());
        });
    for (int t = 0; t < 20; ++t) {
        (void)screen.tick();
    }
    const std::size_t frame = screen.frame();
    CHECK(screen.handle(click()).kind == Transition::Kind::stay);
    CHECK(done == 1);
    REQUIRE(screen.overlay() != nullptr);
    for (int t = 0; t < 100; ++t) {
        (void)screen.tick();
    }
    CHECK(screen.frame() == frame);                                // the scene stands still under the prompt
    CHECK(screen.handle(click()).kind == Transition::Kind::stay);  // the prompt takes the input
    CHECK(done == 1);
    const Transition next = screen.handle(key());  // the prompt closes: what follows comes from `after`
    CHECK(next.kind == Transition::Kind::replace);
    CHECK(after == 1);
    CHECK(screen.overlay() == nullptr);
}

TEST_CASE("landing scene: the end of the click that opens the prompt is no click on it", "[ui][landing]") {
    struct Prompt final : ui::Screen {
        explicit Prompt(int& count) : ups(count) {}
        [[nodiscard]] std::string_view name() const noexcept override { return "prompt"; }
        ui::Transition handle(const ui::InputEvent& e) override {
            ups += e.type == ui::InputEvent::Type::mouse_up ? 1 : 0;
            return ui::Transition::stay();
        }
        void draw(ui::Surface& /*surface*/) override {}
        int& ups;
    };
    int ups = 0;
    ui::LandingScreen screen(std::make_shared<ui::LandingArt>(), {},
                             [&ups] { return ui::Transition::push(std::make_unique<Prompt>(ups)); });
    ui::InputEvent e;
    e.pos = {320, 300};
    e.button = ui::MouseButton::left;
    for (int click = 0; click < 2; ++click) {
        CHECK(ups == 0);
        e.type = ui::InputEvent::Type::mouse_down;
        (void)screen.handle(e);
        e.type = ui::InputEvent::Type::mouse_up;
        (void)screen.handle(e);
    }
    CHECK(ups == 1);  // the second click is the prompt's own
}

TEST_CASE("landing scene: without a prompt the transition of `done` is passed on", "[ui][landing]") {
    LandingScreen screen(art_with_frames(73), {}, [] { return Transition::replace(std::make_unique<Closing>()); });
    CHECK(screen.handle(key()).kind == Transition::Kind::stay);  // a key does not end the scene (#219)
    CHECK(screen.handle(click()).kind == Transition::Kind::replace);
    CHECK(screen.handle(click()).kind == Transition::Kind::stay);  // only once
}

TEST_CASE("landing scene: a right click ends it too, a middle click does not", "[ui][landing]") {
    LandingScreen screen(art_with_frames(73), {}, [] { return Transition::replace(std::make_unique<Closing>()); });
    InputEvent middle = click();
    middle.button = MouseButton::middle;
    CHECK(screen.handle(middle).kind == Transition::Kind::stay);
    InputEvent right = click();
    right.button = MouseButton::right;
    CHECK(screen.handle(right).kind == Transition::Kind::replace);
}

TEST_CASE("landing scene: the text style is font 4 with a shadow below in colour 0x50", "[ui][landing]") {
    const render::TextStyle s = landing_text_style();
    CHECK(s.font == 4);
    CHECK(s.outline_style == 1);
    CHECK(s.outline_colour == 0x50);
    CHECK(s.colours[0] == 0xF5);
    CHECK(s.colours[1] == 0xFD);
    CHECK(s.colours[2] == 0xFC);
}

TEST_CASE("colour search: the original's red window and the never sorted colour 255", "[ui][colour]") {
    formats::Vga6Palette palette{};
    palette[5] = {35, 30, 30};    // nearest, but no colour has the reds 36..40: the run ends before red 35
    palette[6] = {22, 30, 30};    // inside the run
    palette[255] = {30, 30, 30};  // exact, but colour 255 is never a candidate
    const ColourFinder finder(palette);
    CHECK(finder.closest({30, 30, 30}) == 6);
    palette[40] = {40, 0, 0};  // a colour with red 40 ends the run after red 39: 35 is a candidate again
    const ColourFinder with_end(palette);
    CHECK(with_end.closest({30, 30, 30}) == 5);
}

TEST_CASE("boxes: the text ramp by box kind and screen group", "[ui][colour]") {
    CHECK(kNoticeTextBase == 0xA6);     // colony screens (verified over the colonies list)
    CHECK(kNoticeTextBaseMap == 0xA0);  // planets list, galaxy map (#205: shades 0xDC / 0x34 there)
    CHECK(kConfirmTextBase == 0xE6);
    CHECK(box_text_base(kQuestionKindBase, 0) == 0xE0);
}

TEST_CASE("landing scene: the name of the star is typed as in every other box (#1459)", "[ui][landing][text-edit]") {
    auto fonts = std::make_shared<render::FontSet>();
    fonts->faces[3].advance.fill(8);
    auto box = std::make_shared<ui::HomePromptArt>();
    box->fonts = fonts;
    auto picture = std::make_shared<render::Sprite>();
    picture->size = {98, 28};
    box->accept = picture;
    std::string named;
    test::FieldStack f(false);
    auto& scene = f.open<LandingScreen>(art_with_frames(73), ui::LandingTexts{}, [&] {
        return Transition::push(std::make_unique<ui::HomeStarPromptScreen>(
            box, "ol",
            [&](const std::string& name) {
                named = name;
                return Transition::pop();
            },
            ui::kLandingPromptPlace));
    });
    CHECK_FALSE(scene.takes_text());
    f.click({10, 10});
    REQUIRE(scene.overlay() != nullptr);
    CHECK(scene.takes_text());  // the program sends characters now, not keys
    f.key(ui::Key::home);
    f.type("S");
    f.key(ui::Key::enter);
    CHECK(named == "Sol");
}

TEST_CASE("landing scene: marking letters of the star's name ends when another window opens",
          "[ui][landing][text-edit]") {
    auto fonts = std::make_shared<render::FontSet>();
    fonts->faces[3].advance.fill(8);
    auto box = std::make_shared<ui::HomePromptArt>();
    box->fonts = fonts;
    auto picture = std::make_shared<render::Sprite>();
    picture->size = {98, 28};
    box->accept = picture;
    test::FieldStack f(false);
    auto& scene = f.open<LandingScreen>(art_with_frames(73), ui::LandingTexts{}, [&] {
        return Transition::push(std::make_unique<ui::HomeStarPromptScreen>(
            box, "Sol", [](const std::string&) { return Transition::stay(); }, ui::kLandingPromptPlace));
    });
    f.click({10, 10});
    const auto* prompt = dynamic_cast<const ui::HomeStarPromptScreen*>(scene.overlay());
    REQUIRE(prompt != nullptr);
    const render::Point left{ui::kLandingPromptPlace.at.x + ui::kHomePromptNameAt.x - ui::kHomePromptAt.x,
                             ui::kLandingPromptPlace.at.y + ui::kHomePromptNameAt.y - ui::kHomePromptAt.y + 5};
    f.lose_release(left, {left.x + 24, left.y});
    f.type("x");
    CHECK(prompt->state().name == "xSol");
}

TEST_CASE("landing scene: the box over it knows the mode", "[ui][landing][classic][clicks]") {
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        int after = 0;
        stack.push(std::make_unique<LandingScreen>(
            art_with_frames(73), LandingTexts{},
            [] {
                return Transition::push(
                    std::make_unique<NoticeBoxScreen>(std::make_shared<NoticeBoxArt>(), nullptr, "text"));
            },
            [&after] {
                ++after;
                return Transition::replace(std::make_unique<Closing>());
            }));
        test::mouse_part(stack, test::MouseType::mouse_down, {320, 240});
        test::mouse_part(stack, test::MouseType::mouse_up, {320, 240});
        CHECK(after == 0);
        const auto& scene = dynamic_cast<const LandingScreen&>(*stack.top());
        REQUIRE(scene.overlay() != nullptr);
        CHECK(scene.overlay()->remake_input() != classic);  // from its opening on, not only from the next event
        // A notice closes with the right button in Classic only.
        test::mouse_part(stack, test::MouseType::mouse_down, {320, 240}, MouseButton::right);
        test::mouse_part(stack, test::MouseType::mouse_up, {320, 240}, MouseButton::right);
        CHECK(after == (classic ? 1 : 0));
    }
}

// Read in the original's code, not looked at (docs/re/input-fields.md, #2437).
TEST_CASE("landing scene: Classic ends it when the button is let go", "[ui][landing][classic][clicks]") {
    for (const auto button : {MouseButton::left, MouseButton::right}) {
        for (const bool classic : {true, false}) {
            CAPTURE(static_cast<int>(button), classic);
            ScreenStack stack;
            stack.set_original_keys([classic] { return classic; });
            int done = 0;
            stack.push(std::make_unique<LandingScreen>(art_with_frames(73), LandingTexts{}, [&done] {
                ++done;
                return Transition::replace(std::make_unique<Closing>());
            }));
            test::mouse_part(stack, test::MouseType::mouse_down, {320, 240}, button);
            CHECK(done == (classic || button == MouseButton::left ? 0 : 1));  // the left one waits in both modes
            test::mouse_part(stack, test::MouseType::mouse_up, {320, 240}, button);
            CHECK(done == 1);
            CHECK(stack.top()->name() == "closing");
        }
    }
}

TEST_CASE("landing scene: in the Remake the button of the name box lights and sounds as over the map (#2581)",
          "[ui][landing][clicks]") {
    for (const bool classic : {false, true}) {
        for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 540}}) {
            CAPTURE(classic, canvas.w);
            auto box = std::make_shared<ui::HomePromptArt>();
            box->fonts = std::make_shared<render::FontSet>();
            auto picture = std::make_shared<render::Sprite>();
            picture->size = {98, 28};
            box->accept = picture;
            test::FieldStack f(classic);
            f.stack.set_canvas(canvas, {});
            auto& scene = f.open<LandingScreen>(art_with_frames(73), ui::LandingTexts{}, [&] {
                return Transition::push(std::make_unique<ui::HomeStarPromptScreen>(
                    box, "Sol", [](const std::string&) { return Transition::stay(); }, ui::kLandingPromptPlace));
            });
            REQUIRE(scene.held_buttons().size() == 1);  // the scene itself: a click anywhere
            f.click({10, 10});
            REQUIRE(scene.overlay() != nullptr);
            const auto held = scene.held_buttons();
            if (classic) {
                CHECK(held.empty());
                continue;
            }
            const auto own = scene.overlay()->held_buttons();
            REQUIRE(own.size() == 1);
            REQUIRE(held.size() == 1);
            const render::Rect at = scene.overlay()->in_picture(own.front().field);
            CHECK(held.front().field == at);
            CHECK(held.front().at == render::Point{at.x, at.y});
            CHECK(scene.click_sound({at.x + 5, at.y + 5}) == ui::ClickSound::button);
            CHECK(scene.click_sound({at.x - 5, at.y + 5}) == ui::ClickSound::none);
        }
    }
}
