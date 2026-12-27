// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A screen that asks for dots of a size of its own (#1726, docs/design/tall-screens.md): which step it gets in which
// window, how the player changes it, and that no other screen notices.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>

#include "../../src/app/src/wide_stage.hpp"
#include "openmoo2/app/options.hpp"
#include "openmoo2/ui/editor_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

constexpr ui::OwnSize kWanted{ui::kConsoleLeast, 0};

app::Options options() {
    app::Options o;
    o.canvas_from_window = true;  // as a run at the screen
    return o;
}

// The canvas the page gets in this window.
render::Size canvas_of(render::Size window, Widescreen setting, int chosen, ui::OwnSize wanted) {
    const app::OwnStep step = app::own_step(window, options(), setting, chosen, wanted);
    return render::compute_presentation(window, app::run_scaling(options(), setting, false, step.step)).logical;
}

// A full screen with or without a size of its own.
class Page final : public ui::Screen {
public:
    explicit Page(bool own) : own_(own) {}
    [[nodiscard]] std::string_view name() const noexcept override { return own_ ? "own" : "plain"; }
    [[nodiscard]] bool wide() const noexcept override { return true; }
    [[nodiscard]] render::Size largest_canvas() const noexcept override {
        return own_ ? ui::kConsoleLargest : render::Size{1280, 720};
    }
    [[nodiscard]] bool shows_more(render::Size /*canvas*/, render::Size /*than*/) const override { return own_; }
    [[nodiscard]] std::optional<ui::OwnSize> own_size() const override {
        return own_ ? std::optional{kWanted} : std::nullopt;
    }
    void own_size_room(bool larger, bool finer, std::int32_t /*steps*/) override { room = {larger, finer}; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::pop(); }
    void draw(ui::Surface& /*surface*/) override {}
    std::array<bool, 2> room{};

private:
    bool own_;
};

}  // namespace

TEST_CASE("size of its own: the largest whole step with room for the page", "[app][wide][console]") {
    struct Row {
        render::Size window, canvas;
    };
    // The same with both settings of the widescreen: the page never stands at half pixels where a whole step will do.
    for (const Widescreen setting : {Widescreen::crisp, Widescreen::fill}) {
        for (const Row& row :
             {Row{{1280, 720}, {1280, 720}}, Row{{1366, 768}, {1366, 768}}, Row{{1600, 900}, {1600, 900}},
              Row{{1920, 1080}, {960, 540}}, Row{{1920, 1200}, {960, 600}}, Row{{2560, 1440}, {1280, 720}},
              Row{{3440, 1440}, {1720, 720}}, Row{{3840, 1080}, {1920, 540}}, Row{{3840, 2160}, {960, 540}},
              Row{{5120, 1440}, {2560, 720}}}) {
            INFO(row.window.w << " x " << row.window.h);
            CHECK(canvas_of(row.window, setting, 0, kWanted) == row.canvas);
        }
        // A window that is too small for it: as every other screen.
        for (const render::Size window : {render::Size{640, 480}, render::Size{800, 600}}) {
            CHECK(canvas_of(window, setting, 0, kWanted) ==
                  render::compute_presentation(window, app::run_scaling(options(), setting)).logical);
        }
    }
}

TEST_CASE("size of its own: the player makes it larger and finer, up to the ends", "[app][wide][console]") {
    const auto at = [](int finer, int chosen = 0) {
        return app::own_step({2560, 1440}, options(), Widescreen::fill, chosen, {ui::kConsoleLeast, finer});
    };
    // Steps 3 and 2 of this window, 1 has too many dots; "fill" lies at 3 there, a whole number.
    CHECK(at(0) == app::OwnStep{2, true, false});
    CHECK(at(-1) == app::OwnStep{3, false, true, -1});
    CHECK(at(-9) == app::OwnStep{3, false, true, -1});  // more than there are: the number says how many count
    CHECK(at(9) == app::OwnStep{2, true, false});
    // The size chosen in the settings counts here, too.
    CHECK(at(0, 3) == app::OwnStep{3, false, true});
    CHECK(at(0, 2).step == 2);
    // A small window: larger than its only whole step is what all others have.
    const auto small = [](int finer) {
        return app::own_step({1280, 720}, options(), Widescreen::fill, 0, {ui::kConsoleLeast, finer});
    };
    CHECK(small(0) == app::OwnStep{1, true, false});
    CHECK(small(-1) == app::OwnStep{0, false, true, -1});
}

TEST_CASE("size of its own: none in Classic and with a canvas from the command line", "[app][wide][console][classic]") {
    app::Options classic = options();
    classic.presentation = app::Presentation::classic;
    CHECK(app::own_step({2560, 1440}, classic, Widescreen::fill, 0, kWanted) == app::OwnStep{});
    app::Options fixed;
    fixed.canvas_width = 1600;
    CHECK(app::own_step({2560, 1440}, fixed, Widescreen::fill, 0, kWanted) == app::OwnStep{});
}

TEST_CASE("size of its own: the screens below keep their canvas", "[app][wide][console]") {
    ui::ScreenStack stack;
    stack.set_canvas({854, 480});
    auto below = std::make_unique<Page>(false);
    const Page& plain = *below;
    stack.push(std::move(below));
    CHECK_FALSE(stack.own_size().has_value());
    auto page = std::make_unique<Page>(true);
    Page& own = *page;
    stack.push(std::move(page));
    REQUIRE(stack.own_size() == kWanted);
    // As the app does it: the whole window for this page, and the word that both sizes are left.
    stack.set_canvas({1720, 720}, {.now = true, .other_canvases = true, .automatic = {1148, 480}});
    stack.own_size_room(true, true, 0);
    CHECK(stack.picture_size() == render::Size{1720, 720});
    CHECK(own.canvas_width() == 1720);
    CHECK((own.room[0] && own.room[1]));
    CHECK(plain.canvas_width() == 854);
    stack.handle({});  // closes
    stack.set_canvas({1148, 480});
    CHECK(stack.picture_size() == render::Size{1148, 480});
}
