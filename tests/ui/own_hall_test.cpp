// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The council hall from a picture of the player's own (#904): which picture a window takes, which seats are seen, who
// sits where, and that nothing changes without one. All pictures are made up here.
#include "openmoo2/ui/own_hall.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include "../made_up_hall.hpp"
#include "openmoo2/ui/council_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

constexpr render::Size kWide{1600, 900};

// A sprite in one colour: a disc, or a block when `round` is false.
std::shared_ptr<const render::Sprite> sprite(render::Size size, std::uint8_t colour, bool round) {
    auto out = std::make_shared<render::Sprite>();
    out->size = size;
    out->coding = render::Sprite::Coding::raw;
    for (std::int32_t y = 0; y < size.h; ++y) {
        for (std::int32_t x = 0; x < size.w; ++x) {
            const double u = (2.0 * x / (size.w - 1)) - 1;
            const double v = (2.0 * y / (size.h - 1)) - 1;
            out->bytes.push_back(!round || (u * u) + (v * v) <= 1 ? colour : std::uint8_t{0});
        }
    }
    return out;
}

// The meeting's art: voter k has the colour 100 + k on the left seats and 120 + k on the right ones, speaking 20 more
// in blue. The banners are 200 and 201.
std::shared_ptr<ui::CouncilArt> art_of(std::size_t voters) {
    auto art = std::make_shared<ui::CouncilArt>();
    art->text.assign(0x1C - 0x0B + 1, "t");
    formats::PalettePart colours;
    colours.start = 0;
    for (std::size_t i = 0; i < 256; ++i) {
        const auto v = static_cast<std::uint8_t>(i / 4);
        colours.colours.push_back(i < 100 ? formats::Vga6{v, v, v}
                                          : formats::Vga6{static_cast<std::uint8_t>(10 + (i % 20)),
                                                          static_cast<std::uint8_t>(i >= 120 ? 50 : 20),
                                                          static_cast<std::uint8_t>(i >= 200 ? 60 : 5)});
    }
    art->palette = colours;
    art->chamber = sprite({640, 480}, 30, false);
    for (std::size_t k = 0; k < voters; ++k) {
        art->idle[k] = sprite({77, 94}, static_cast<std::uint8_t>(100 + k), true);
        for (std::size_t side = 0; side < 2; ++side) {
            const auto colour = static_cast<std::uint8_t>(100 + (20 * side) + k);
            art->large[k][side].idle = sprite({77, 94}, colour, true);
            art->large[k][side].speaking.assign(2, sprite({77, 94}, 99, true));
        }
    }
    art->banner = {sprite({206, 255}, 200, false), sprite({206, 255}, 201, false)};
    return art;
}

// A meeting with that many voters; the human is voter `human`, moved to the end as sim::council_view does with more
// than six.
sim::CouncilView meeting(std::size_t voters, std::size_t human) {
    sim::CouncilView v;
    v.candidate = {20, 21};
    v.candidate_votes = {9, 8};
    v.candidate_leader = {"A", "B"};
    v.human = static_cast<int>(human);
    for (std::size_t k = 0; k < voters; ++k) {
        sim::CouncilVoterView w;
        w.empire = static_cast<int>(k);
        w.votes = static_cast<int>(20 - k);
        w.vote = k == human ? -1 : 1;
        w.place = static_cast<int>(k);
        v.voters.push_back(w);
    }
    if (voters > sim::kCouncilSeats) {
        std::ranges::stable_partition(v.voters, [&](const auto& w) { return w.empire != v.human; });
    }
    return v;
}

// One made-up picture; `opened` counts how often it is read.
std::shared_ptr<ui::OwnHalls> halls(render::Size size, const std::vector<render::PictureWindow>& windows,
                                    int* opened = nullptr) {
    auto out = std::make_shared<ui::OwnHalls>();
    out->halls.push_back({"made-up", size, windows, 45});
    out->open = [size, windows, opened](std::size_t) {
        if (opened != nullptr) {
            ++*opened;
        }
        return std::make_shared<const formats::RgbImage>(test::painted_hall(size, windows));
    };
    return out;
}

std::unique_ptr<ui::CouncilScreen> screen_of(std::size_t voters, std::size_t human) {
    auto out = std::make_unique<ui::CouncilScreen>(
        meeting(voters, human), art_of(voters), [](int) { return sim::CouncilOutcome{}; },
        [](int, int) { return ui::Transition::pop(); });
    out->set_remake(true);
    return out;
}

ui::SceneFrame frame_of(render::Size area) {
    const double scale = area.h / 480.0;
    return {area, (area.w - (640 * scale)) / 2, 0, scale};
}

std::array<int, 3> pixel(const render::Rgba32Image& picture, std::int32_t x, std::int32_t y) {
    const std::size_t at = (static_cast<std::size_t>(y) * picture.pitch()) + (static_cast<std::size_t>(x) * 4);
    return {picture.bytes[at], picture.bytes[at + 1], picture.bytes[at + 2]};
}

// The voter whose colour stands in a window: the red part is 10 + k (6 bits), the green part tells the side.
int voter_in(const render::Rgba32Image& picture, const render::PictureWindow& w, bool& left) {
    const auto [r, g, b] = pixel(picture, w.x, w.y);
    if (g < 60) {
        return -1;  // the empty window
    }
    left = g < 120;
    return ((r * 63 + 127) / 255) - 10;
}

void key(ui::CouncilScreen& screen, ui::Key k = ui::Key::enter) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    screen.handle(e);
}

}  // namespace

TEST_CASE("own pictures: a window takes the nearest shape that covers it", "[ui][own]") {
    ui::OwnHalls three;
    three.halls = {{"32x9", {3200, 900}, {}}, {"16x9", {1600, 900}, {}}, {"21x9", {2100, 900}, {}}};
    const auto chosen = [&](render::Size window) { return three.halls[*ui::choose_hall(three, window)].name; };
    CHECK(chosen({1920, 1080}) == "16x9");
    CHECK(chosen({1920, 1200}) == "16x9");
    CHECK(chosen({1024, 768}) == "16x9");
    CHECK(chosen({3440, 1440}) == "21x9");  // 2 % wider than the picture: it loses a little above and below
    CHECK(chosen({2560, 1080}) == "21x9");
    CHECK(chosen({5120, 1440}) == "32x9");
    CHECK(chosen({2200, 1080}) == "21x9");
    CHECK(chosen({7680, 1080}) == "32x9");  // nothing covers it: the widest
    CHECK_FALSE(ui::choose_hall({}, {1920, 1080}));
    three.halls = {{"none", {0, 0}, {}}};
    CHECK_FALSE(ui::choose_hall(three, {1920, 1080}));
}

TEST_CASE("own pictures: the picture covers the window in its own proportions", "[ui][own]") {
    // As wide as the window or cut evenly at the sides.
    ui::HallPlace p = ui::place_hall({1600, 900}, {1920, 1080});
    CHECK(p == ui::HallPlace{0, 0, 1.2});
    p = ui::place_hall({1600, 900}, {1440, 1080});
    CHECK(p.scale == 1.2);
    CHECK(p.left == -240);
    CHECK(p.top == 0);
    // Hardly wider: cut above and below.
    p = ui::place_hall({3000, 1000}, {3090, 1000});
    CHECK(p.left == 0);
    CHECK(p.top < 0);
    CHECK(p.top > -20);
    // Much wider: the whole height, and room at the sides.
    p = ui::place_hall({1600, 900}, {3200, 900});
    CHECK(p == ui::HallPlace{800, 0, 1});
}

TEST_CASE("own pictures: seats are the windows of which at least four fifths are seen", "[ui][own]") {
    const std::vector<render::PictureWindow> all = test::hall_windows(kWide);
    const auto seats = [&](render::Size area) { return ui::seen_windows(all, ui::place_hall(kWide, area), area); };
    CHECK(seats(kWide) == all);
    // The edge of a narrower window cuts a tenth of the outermost pair off: still seats, at their new places.
    const std::int32_t left = all[0].x - (all[0].w / 2);
    const std::vector<render::PictureWindow> little = seats({kWide.w - (2 * (left + (all[0].w / 10))), kWide.h});
    REQUIRE(little.size() == 12);
    CHECK(little[0].x < all[0].w / 2);
    // Three tenths: nobody sits there. A much narrower window loses one pair after the other.
    CHECK(seats({kWide.w - (2 * (left + (all[0].w * 3 / 10))), kWide.h}).size() == 10);
    CHECK(seats({1200, 900}).size() == 8);
}

TEST_CASE("own pictures: eleven voters sit at once in the original's order", "[ui][own]") {
    const std::vector<render::PictureWindow> windows = test::hall_windows(kWide);
    auto screen = screen_of(11, 3);  // the human has the fourth most votes and stands last in the list
    screen->set_own_halls(halls(kWide, windows));
    const ui::TrueScene scene = screen->true_scene(frame_of(kWide));
    REQUIRE(scene.picture != nullptr);
    CHECK(scene.picture->size == kWide);
    for (std::size_t seat = 0; seat < 12; ++seat) {
        INFO("seat " << seat);
        bool left = false;
        const int voter = voter_in(*scene.picture, windows[seat], left);
        const int empire = voter < 0 ? -1 : meeting(11, 3).voters[static_cast<std::size_t>(voter)].empire;
        CHECK(empire == (seat < 11 ? static_cast<int>(seat) : -1));
        if (voter >= 0) {
            CHECK(left == (seat % 2 == 0));  // each side has the head that looks to the middle
        }
    }
    // No text about rounds: one round is enough.
    CHECK(ui::council_rounds(meeting(11, 3), 12) == 1);
    CHECK(ui::council_rounds(meeting(11, 3), 10) == 2);
    CHECK(ui::council_rounds(meeting(11, 3)) == 2);
    CHECK(ui::council_rounds(meeting(5, 3)) == 1);
}

TEST_CASE("own pictures: with fewer seats than voters they come in rounds", "[ui][own]") {
    const sim::CouncilView view = meeting(11, 3);
    const auto art = art_of(11);
    ui::CouncilState state;
    state.stage = ui::CouncilStage::vote_menu;  // the human votes last, in the last round
    const auto show = ui::council_hall_show(*art, view, state, 8, [](std::size_t) { return true; });
    REQUIRE(show.heads.size() == 3);
    CHECK(show.heads[2].seat == 2);
    CHECK(show.heads[2].picture == art->large[10][0].speaking[0].get());  // and speaks
    CHECK(show.figures.size() == 2);
}

TEST_CASE("own pictures: the vote is the same with and without", "[ui][own]") {
    for (const std::size_t voters : {5U, 11U}) {
        auto plain = screen_of(voters, 3);
        auto own = screen_of(voters, 3);
        own->set_own_halls(halls(kWide, test::hall_windows(kWide)));
        std::set<std::uint64_t> pictures;
        for (int i = 0; i < 40 && plain->state().stage != ui::CouncilStage::finished; ++i) {
            pictures.insert(own->true_scene(frame_of(kWide)).number);
            CHECK(own->state().stage == plain->state().stage);
            CHECK(own->state().step == plain->state().step);
            CHECK(own->state().vote == plain->state().vote);
            REQUIRE(own->state().steps.size() == plain->state().steps.size());
            for (std::size_t s = 0; s < own->state().steps.size(); ++s) {
                CHECK(own->state().steps[s].empire == plain->state().steps[s].empire);
            }
            key(*plain);
            key(*own);
            for (int t = 0; t < 7; ++t) {
                plain->tick();
                own->tick();
            }
        }
        CHECK(plain->state().stage == ui::CouncilStage::finished);
        CHECK(own->state().stage == ui::CouncilStage::finished);
        CHECK(pictures.size() > 3);  // the speaking heads move
    }
}

TEST_CASE("own pictures: draw() leaves the hall open and draws the texts alone", "[ui][own]") {
    auto screen = screen_of(5, 3);
    screen->set_own_halls(halls(kWide, test::hall_windows(kWide)));
    ui::ScreenStack stack;
    stack.push(std::move(screen));
    const ui::TrueScene scene = stack.true_scene(frame_of(kWide));
    REQUIRE(scene.picture != nullptr);
    CHECK(scene.holes[0] != scene.holes[1]);
    ui::Surface surface;
    for (const std::uint8_t hole : scene.holes) {
        stack.set_scene_hole(hole);
        stack.draw(surface);
        CHECK(std::ranges::all_of(surface.pixels().pixels(), [&](std::uint8_t i) { return i == hole; }));  // no fonts
    }
    // Without a frame the original's hall is back.
    CHECK(stack.true_scene({}).picture == nullptr);
    stack.draw(surface);
    CHECK(surface.pixels().at({320, 100}) == 30);
}

TEST_CASE("own pictures: no picture, a broken one or too few windows give the usual hall", "[ui][own]") {
    auto plain = screen_of(5, 3);
    ui::Surface before;
    plain->draw(before);
    const auto same = [&](std::shared_ptr<const ui::OwnHalls> given, render::Size area) {
        auto screen = screen_of(5, 3);
        screen->set_own_halls(std::move(given));
        CHECK(screen->true_scene(frame_of(area)).picture == nullptr);
        ui::Surface surface;
        screen->draw(surface);
        CHECK(std::ranges::equal(surface.pixels().pixels(), before.pixels().pixels()));
    };
    const std::vector<render::PictureWindow> windows = test::hall_windows(kWide);
    same(nullptr, kWide);
    same(std::make_shared<ui::OwnHalls>(), kWide);
    same(halls(kWide, test::hall_windows(kWide, 2)), kWide);  // four windows
    same(halls(kWide, windows), {500, 900});                  // six are not seen in such a narrow window
    auto broken = halls(kWide, windows);
    broken->open = [](std::size_t) { return std::shared_ptr<const formats::RgbImage>{}; };
    same(broken, kWide);
    auto other = halls(kWide, windows);  // the file was changed meanwhile
    other->open = [](std::size_t) {
        return std::make_shared<const formats::RgbImage>(test::painted_hall({320, 180}, {}));
    };
    same(other, kWide);
}

TEST_CASE("own pictures: a hall that cannot be read makes room for another one (#1489)", "[ui][own]") {
    const std::vector<render::PictureWindow> windows = test::hall_windows(kWide);
    auto two = halls(kWide, windows);
    two->halls.insert(two->halls.begin(), {"damaged", kWide, windows, 45});  // of the same shape, and first
    const auto good = two->open;
    two->open = [good](std::size_t i) { return i == 0 ? std::shared_ptr<const formats::RgbImage>{} : good(i); };
    auto screen = screen_of(5, 3);
    screen->set_own_halls(two);
    CHECK(screen->true_scene(frame_of(kWide)).picture != nullptr);
    CHECK(screen->true_scene(frame_of({1280, 720})).picture != nullptr);  // also after the window changed
}

TEST_CASE("own pictures: a picture is read once and painted again only when something moves", "[ui][own]") {
    int opened = 0;
    auto screen = screen_of(5, 3);
    screen->set_own_halls(halls(kWide, test::hall_windows(kWide), &opened));
    const std::uint64_t first = screen->true_scene(frame_of(kWide)).number;
    CHECK(screen->true_scene(frame_of(kWide)).number == first);
    REQUIRE(screen->true_scene(frame_of({1280, 720})).picture != nullptr);
    CHECK(screen->true_scene(frame_of({1280, 720})).picture->size == render::Size{1280, 720});
    CHECK(opened == 1);
}

TEST_CASE("own pictures: a much wider window has the mirror image at the sides, dark at the end", "[ui][own]") {
    auto screen = screen_of(5, 3);
    screen->set_own_halls(halls(kWide, test::hall_windows(kWide)));
    const render::Size area{3600, 900};
    const ui::TrueScene scene = screen->true_scene(frame_of(area));
    REQUIRE(scene.picture != nullptr);
    const auto inside = pixel(*scene.picture, 1002, 400);
    const auto outside = pixel(*scene.picture, 997, 400);
    CHECK(std::abs(inside[0] - outside[0]) < 12);
    CHECK(pixel(*scene.picture, 5, 400) == std::array<int, 3>{0, 0, 0});
    CHECK(pixel(*scene.picture, 3595, 400) == std::array<int, 3>{0, 0, 0});
}

TEST_CASE("own pictures: nothing of the old hall is left in a candidate", "[ui][own]") {
    // The old hall: dark with a bright column; the figure (colour 180) is mixed with it as in the original.
    formats::Palette grey;
    for (std::size_t i = 0; i < 256; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        grey.colors[i] = {v, v, v};
    }
    render::Framebuffer8 old_hall({640, 480}, 20);
    old_hall.fill_rect({180, 0, 30, 480}, 140);
    render::Sprite figure;
    figure.size = {206, 255};
    figure.coding = render::Sprite::Coding::raw;
    const render::Point at{115, 225};
    for (std::int32_t y = 0; y < figure.size.h; ++y) {
        const double shine = 0.36 + (0.64 * std::clamp((y + at.y - 347) / 98.0, 0.0, 1.0));
        for (std::int32_t x = 0; x < figure.size.w; ++x) {
            const int behind = old_hall.at({x + at.x, y + at.y});
            figure.bytes.push_back(static_cast<std::uint8_t>(((1 - shine) * 180) + (shine * behind) + 0.5));
        }
    }
    const render::Size size{1280, 480};
    formats::RgbImage wall{1280, 480, std::vector<std::uint8_t>(std::size_t{1280} * 480 * 3, 100)};
    ui::HallPainter painter(std::make_shared<const formats::RgbImage>(std::move(wall)), {}, ui::place_hall(size, size),
                            {size, 320, 0, 1}, old_hall, grey);
    const render::Rgba32Image& shown = painter.paint({{}, {{&figure, at, 0}}});
    for (const std::int32_t row : {230, 300, 346, 380, 410, 440, 460, 475}) {
        INFO("row " << row);
        const int before_column = pixel(shown, 320 + 150, row)[0];
        const int in_column = pixel(shown, 320 + 195, row)[0];
        CHECK(std::abs(before_column - in_column) <= 5);
        CHECK(before_column >= 100);  // between the wall (100) and the figure (180), never darker than both
        CHECK(before_column <= 182);
    }
    CHECK(pixel(shown, 320 + 150, 300)[0] > 165);                 // its own colour, a little of the wall
    CHECK(std::abs(pixel(shown, 320 + 150, 470)[0] - 100) <= 1);  // nothing of it at the feet
    CHECK(pixel(shown, 320 + 20, 300)[0] == 100);                 // beside it the wall
}
