// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The music when screens close and open within one pass of the main loop (#1402): made-up screens, a recorder for the
// music.
#include "openmoo2/app/screen_music.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/app/menus.hpp"
#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// Writes down the tracks.
class Tracks final : public audio::AudioBackend {
public:
    std::vector<int> started;
    audio::Room room = audio::Room::none;
    void enter_room(audio::Room r) override { room = r; }
    bool start_music(audio::TrackId track, bool /*loop*/) override {
        started.push_back(track);
        playing_ = true;
        return true;
    }
    void stop_music() override {
        started.push_back(0);
        playing_ = false;
    }
    bool music_playing() const override { return playing_; }
    bool play_effect(std::uint8_t /*entry*/, int /*pitch*/) override { return true; }

private:
    bool playing_ = false;
};

// A screen with the name of a real one. A click closes it; its first ticks open the windows given, one after the other.
class Named final : public ui::Screen {
public:
    explicit Named(std::string name, std::vector<std::string> opens = {})
        : name_(std::move(name)), opens_(std::move(opens)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    ui::Transition handle(const ui::InputEvent& e) override {
        return e.type == ui::InputEvent::Type::mouse_down ? ui::Transition::pop() : ui::Transition::stay();
    }
    ui::Transition tick() override {
        if (opens_.empty()) {
            return ui::Transition::stay();
        }
        const std::string next = opens_.front();
        opens_.erase(opens_.begin());
        return ui::Transition::push(std::make_unique<Named>(next));
    }
    void draw(ui::Surface& /*surface*/) override {}

private:
    std::string name_;
    std::vector<std::string> opens_;
};

// A window of a story: a click lets the next one take its place, a room fades as the real one does.
class Told final : public ui::Screen {
public:
    explicit Told(std::vector<std::string> names) : names_(std::move(names)) {}
    [[nodiscard]] std::string_view name() const noexcept override { return names_.front(); }
    ui::Transition handle(const ui::InputEvent& e) override {
        if (e.type != ui::InputEvent::Type::mouse_down) {
            return ui::Transition::stay();
        }
        const bool room = names_.front().starts_with("room-");
        std::vector<std::string> rest(names_.begin() + 1, names_.end());
        auto next = rest.empty() ? ui::Transition::pop() : ui::Transition::replace(std::make_unique<Told>(rest));
        return std::move(next).fading(room, room);
    }
    void draw(ui::Surface& /*surface*/) override {}

private:
    std::vector<std::string> names_;
};

// The screens and the music, driven as the main loop does it.
struct Loop {
    Tracks tracks;
    audio::GameAudio music{tracks, [](unsigned) { return 0U; }};
    ui::ScreenStack stack;

    // One pass: perhaps a click, then the ticks, then the music of the picture.
    void pass(bool click = false, int ticks = 1) {
        if (click) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::mouse_down;
            e.button = ui::MouseButton::left;
            stack.handle(e);
        }
        for (int n = 0; n < ticks; ++n) {
            app::tick_screens(stack, music);
        }
        app::music_of_screens(stack, music);
    }
    [[nodiscard]] std::string top() { return std::string{stack.top()->name()}; }
};

}  // namespace

TEST_CASE("music of screens: a room clicked away takes its music along, though the next window opens at once",
          "[app][audio]") {
    const int ticks = GENERATE(1, 3);  // a late picture makes up for several ticks
    Loop loop;
    loop.stack.push(std::make_unique<Named>("galaxy-map", std::vector<std::string>{"invader-room", "turn-summary"}));
    loop.pass();
    REQUIRE(loop.top() == "invader-room");
    CHECK(loop.tracks.started == std::vector<int>{120});
    loop.pass(true, ticks);
    REQUIRE(loop.top() == "turn-summary");
    CHECK(loop.tracks.started == std::vector<int>{120, 1});
    loop.pass(true, ticks);  // the map again: its music goes on
    CHECK(loop.tracks.started == std::vector<int>{120, 1});
}

TEST_CASE("music of screens: the windows after a battle have the map's music", "[app][audio]") {
    Loop loop;
    loop.stack.push(std::make_unique<Named>(
        "turn-battles", std::vector<std::string>{"tactical", "colony-popup", "ground-combat", "battle-target"}));
    loop.pass();
    REQUIRE(loop.top() == "tactical");
    CHECK(loop.tracks.started == std::vector<int>{4});
    loop.pass(true);
    REQUIRE(loop.top() == "colony-popup");
    CHECK(loop.tracks.started == std::vector<int>{4, 1});
    loop.pass(true);
    REQUIRE(loop.top() == "ground-combat");
    CHECK(loop.tracks.started == std::vector<int>{4, 1, 10});
    loop.pass(true);
    REQUIRE(loop.top() == "battle-target");
    CHECK(loop.tracks.started == std::vector<int>{4, 1, 10, 1});
}

TEST_CASE("music of screens: a box has the room of the screen behind it, also right after a talk or a film (#1880)",
          "[app][audio]") {
    using audio::Room;
    for (const std::string first : {"audience", "video"}) {
        CAPTURE(first);
        Loop loop;
        loop.music.set_rooms(true);
        loop.stack.push(
            std::make_unique<Named>("galaxy-map", std::vector<std::string>{first, "notice-box", "council"}));
        loop.pass();
        REQUIRE(loop.top() == first);
        CHECK(loop.tracks.room == (first == "video" ? Room::none : Room::hall));
        loop.pass(true);  // the map is in front for a moment only
        REQUIRE(loop.top() == "notice-box");
        CHECK(loop.tracks.room == Room::bridge);
        loop.pass(true);
        REQUIRE(loop.top() == "council");
        CHECK(loop.tracks.room == Room::hall);
    }
    // A box over a talk stays in the hall.
    Loop loop;
    loop.music.set_rooms(true);
    loop.stack.push(std::make_unique<Named>("audience", std::vector<std::string>{"confirm-box"}));
    loop.pass();
    REQUIRE(loop.top() == "confirm-box");
    CHECK(loop.tracks.room == Room::hall);
    loop.pass(false, 3);
    CHECK(loop.tracks.room == Room::hall);
}

TEST_CASE("music of screens: over a page of the settings the music goes on", "[app][audio]") {
    Loop loop;
    loop.stack.push(std::make_unique<Named>("tactical", std::vector<std::string>{"settings"}));
    loop.pass();  // the settings are in front before the battle's music was asked for
    REQUIRE(loop.top() == "settings");
    CHECK(loop.tracks.started.empty());
    loop.pass(true);
    CHECK(loop.tracks.started == std::vector<int>{4});
}

TEST_CASE("menus: F10 opens nothing over a film, which it ends like every key", "[app][menus]") {
    for (const auto& [name, opens] : {std::pair{"video", false}, {"event-clip", false}, {"notice-box", true}}) {
        INFO(name);
        ui::ScreenStack stack;
        stack.push(std::make_unique<Named>("galaxy-map"));
        stack.push(std::make_unique<Named>(name));
        CHECK(app::settings_may_open(stack) == opens);
    }
}

TEST_CASE("music of screens: the music of a campaign's room ends with the room, help over it changes nothing",
          "[app][audio]") {
    const bool fades = GENERATE(false, true);
    Loop loop;
    if (!fades) {
        loop.stack.set_fade_speed(0);
    }
    const auto go_on = [&] {
        loop.pass(true);
        for (int n = 0; n < 200; ++n) {
            loop.pass();
        }
    };
    loop.stack.push(std::make_unique<Named>("galaxy-map"));
    loop.pass();
    CHECK(loop.tracks.started == std::vector<int>{1});
    loop.stack.push(
        std::make_unique<Told>(std::vector<std::string>{"room-invaders", "titled-box", "portrait-box", "room-news"}));
    loop.pass();
    CHECK(loop.tracks.started == std::vector<int>{1, 120});
    // Help over the room, for a while.
    loop.stack.push(std::make_unique<Named>("key-help"));
    for (int n = 0; n < 5; ++n) {
        loop.pass();
    }
    REQUIRE(loop.top() == "key-help");
    CHECK(loop.tracks.started == std::vector<int>{1, 120});
    go_on();
    REQUIRE(loop.top() == "room-invaders");
    CHECK(loop.tracks.started == std::vector<int>{1, 120});
    go_on();
    REQUIRE(loop.top() == "titled-box");
    CHECK(loop.tracks.started == std::vector<int>{1, 120, 1});
    go_on();
    REQUIRE(loop.top() == "portrait-box");
    CHECK(loop.tracks.started == std::vector<int>{1, 120, 1});  // it goes on
    go_on();
    REQUIRE(loop.top() == "room-news");
    REQUIRE(loop.tracks.started.size() == 4);
    go_on();
    REQUIRE(loop.top() == "galaxy-map");
    CHECK(loop.tracks.started.back() == 1);
}
