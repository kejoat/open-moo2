// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sound server restarts while the game runs (#1579), with a made-up server and clock: nothing is heard.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <memory>
#include <vector>

#include "../../src/app/src/game_sound.hpp"
#include "../formats/lbx_builder.hpp"
#include "../formats/text_builder.hpp"
#include "../formats/wav_builder.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/formats/disc.hpp"

using namespace openmoo2;
using namespace std::chrono_literals;

namespace {

constexpr std::uint32_t kRate = 8000;        // samples and bytes in a second
constexpr std::size_t kTrack = kRate * 100;  // longer than what is queued ahead
constexpr auto kTick = std::chrono::milliseconds{55};

class MadeUpSink;

// The server and the card, and what the program sees of them.
struct Server {
    bool answers = true;
    bool hangs = false;         // it neither answers nor says no
    bool default_named = true;  // false: the device is there, the system has not yet said that it is the one to take
    bool frozen = false;        // the game itself has asked a server that hangs
    bool card = true;
    bool plays = true;  // false: the connection is dead and says nothing (PipeWire)
    bool connected = false;
    int connections = 0;
    std::vector<MadeUpSink*> sinks{};
    app::SoundWatch::Clock::time_point now{1h};
};

class MadeUpSink final : public audio::AudioSink {
public:
    explicit MadeUpSink(Server& server) : server_(server) { server_.sinks.push_back(this); }
    bool open(const audio::PcmFormat& f) override {
        format = f;
        queued = 0;
        is_open = false;
        if (!server_.connected) {
            server_.frozen = server_.frozen || server_.hangs;
            if (!server_.answers) {
                return false;
            }
            server_.connected = server_.plays = true;
            ++server_.connections;
        }
        is_open = server_.card && server_.default_named;
        return is_open;
    }
    void queue(std::span<const std::uint8_t> s) override {
        first = queued == 0 && !s.empty() ? s.front() : first;
        queued += is_open ? s.size() : 0;
    }
    std::size_t queued_bytes() const override { return queued; }
    bool is_clock() const noexcept override { return is_open; }
    void close() override {
        queued = 0;
        is_open = false;
    }
    bool set_gain(int) noexcept override { return true; }

    audio::PcmFormat format{};
    std::size_t queued = 0;
    std::uint8_t first = 0;  // the sample that began the queue
    bool is_open = false;

private:
    Server& server_;
};

// The game with music and effects of made-up archives, and the player's time.
struct Play {
    std::filesystem::path dir = test::unique_root("game-sound");
    std::unique_ptr<content::DataFiles> files = make_files();
    Server server{};
    bool asked = false;
    app::GameSound sound{files.get(), system(), 100, 100};
    audio::GameAudio game{sound, [](unsigned) { return 0U; }};

    std::unique_ptr<content::DataFiles> make_files() const {
        std::filesystem::create_directories(dir);
        auto track = test::make_wav(1, kRate, 8, kTrack);
        for (std::size_t i = 0; i < kTrack; ++i) {  // each second has its number for a sample
            track[track.size() - kTrack + i] = static_cast<std::uint8_t>(i / kRate);
        }
        test::write_galaxy_file(dir / "STREAM.LBX", test::make_lbx(std::vector<formats::Bytes>(8, track)));
        const auto effect = test::make_wav(1, kRate, 8, kRate);
        test::write_galaxy_file(dir / "SOUND.LBX", test::make_lbx(std::vector<formats::Bytes>(60, effect)));
        return std::make_unique<content::DataFiles>(dir);
    }
    app::SoundSystem system() {
        return {.stream = [this] { return std::make_unique<MadeUpSink>(server); },
                .drop =
                    [this] {
                        for (MadeUpSink* const s : server.sinks) {
                            s->close();
                        }
                        server.connected = false;
                    },
                .ask =
                    [this] {  // the other process takes a tick to answer
                        asked = !asked;
                        return server.hangs || asked           ? platform::SoundAnswer::waiting
                               : server.answers && server.card ? platform::SoundAnswer::yes
                                                               : platform::SoundAnswer::no;
                    },
                .now = [this] { return server.now; }};
    }
    // The program runs for a while: what the device takes, and a tick of the screen.
    void run(std::chrono::milliseconds time, std::chrono::milliseconds step = kTick) {
        for (auto t = 0ms; t < time; t += step) {
            server.now += step;
            for (MadeUpSink* const s : server.sinks) {
                if (server.plays && s->is_open) {
                    s->queued -= std::min(s->queued, static_cast<std::size_t>(step.count()) * kRate / 1000);
                }
            }
            tick();
        }
    }
    void tick() {
        game.follow_screen("galaxy-map");
        game.tick();
        if (sound.take_reconnected()) {
            game.device_came();
        }
    }
    [[nodiscard]] std::size_t music_queue() const { return server.sinks.front()->queued; }
};

}  // namespace

TEST_CASE("game sound: a dead connection is noticed, and the music goes on where it was", "[app][audio]") {
    Play p;
    p.run(10500ms);
    REQUIRE(p.server.connections == 1);
    REQUIRE(p.music_queue() > 0);
    p.server.plays = false;
    p.server.answers = false;  // the server needs a moment to start
    p.run(5s);
    CHECK(p.server.connections == 1);
    p.server.answers = true;
    p.run(5s);
    CHECK(p.server.connections == 2);
    CHECK(p.game.current_track() != 0);
    CHECK(p.server.sinks.front()->first == 10);  // the second at which it stopped
    CHECK(p.music_queue() > 0);
    p.run(60s);
    CHECK(p.server.connections == 2);  // once is enough
}

TEST_CASE("game sound: after a lost device the connection is made anew, though the queue goes on", "[app][audio]") {
    Play p;
    p.run(1s);
    p.sound.device_gone();
    p.run(1s);
    CHECK(p.server.connections == 1);  // the server needs a moment
    p.run(2s);
    CHECK(p.server.connections == 2);
    // The card is gone, not the server: the connection stays, and the next card is taken.
    p.server.card = false;
    p.sound.device_gone();
    p.run(200s);
    CHECK(p.server.connections == 2);
    p.server.card = true;
    p.sound.device_came();
    p.game.device_came();
    p.run(3s);
    CHECK(p.server.connections == 3);
    CHECK(p.music_queue() > 0);
}

TEST_CASE("game sound: music that was wanted without a server comes with it", "[app][audio]") {
    Play p;
    p.run(10s);
    REQUIRE(p.sound.music_level() == 100);
    p.server.plays = p.server.answers = false;
    p.sound.device_gone();
    p.run(3s);
    p.game.follow_screen("tactical");  // another track, which nobody can play now
    CHECK(p.game.current_track() == 0);
    CHECK(p.sound.music_level() == 0);  // the old one does not fade: the new connection would play it on (#1674)
    p.server.answers = true;
    for (int i = 0; i < 100; ++i) {
        p.server.now += kTick;
        p.game.tick();
        if (p.sound.take_reconnected()) {
            p.game.device_came();
        }
    }
    CHECK(p.game.current_track() != 0);
    CHECK(p.music_queue() > 0);
    CHECK(p.server.sinks.front()->first == 0);  // from its beginning, and it comes up
    CHECK(p.sound.music_level() == 100);
}

TEST_CASE("game sound: effects alone notice it, too, and clicking on does not hide it", "[app][audio]") {
    Play p;
    p.game.set_volumes(0, 100);
    p.game.effect(audio::Effect::click);
    p.run(500ms);
    p.server.plays = false;
    for (int i = 0; i < 10; ++i) {
        p.game.effect(audio::Effect::click);
        p.run(500ms);
    }
    CHECK(p.server.connections == 2);
}

TEST_CASE("game sound: a program that stood, a slow computer and no sound card restart nothing", "[app][audio]") {
    {
        Play p;  // the window was held for a minute and a half, then the ticks come at once
        p.run(1s);
        p.server.now += 90s;
        for (int i = 0; i < 2000; ++i) {
            p.tick();
        }
        p.run(1s);
        CHECK(p.server.connections == 1);
    }
    {
        Play p;  // one picture in two seconds, and the device takes its sound late
        p.run(60s, 2000ms);
        p.server.plays = false;
        p.run(20s, 2000ms);
        p.server.plays = true;
        p.run(20s, 2000ms);
        CHECK(p.server.connections == 1);
    }
    {
        Play p;  // no card from the beginning
        p.server.card = false;
        p.run(300s);
        CHECK(p.server.connections == 1);
    }
    {
        Play p;  // no server from the beginning
        p.server.answers = false;
        p.run(300s);
        CHECK(p.server.connections == 0);
    }
}

TEST_CASE("game sound: a sound that stays where it is, is tried more and more seldom; a film is left alone",
          "[app][audio]") {
    Play p;
    p.run(1s);
    const auto hold = [&p] {  // the player has stopped the device in the system
        p.server.plays = false;
        p.run(kTick);
    };
    for (int i = 0; i < 6000; ++i) {  // five and a half minutes
        hold();
    }
    CHECK(p.server.connections > 2);
    CHECK(p.server.connections < 12);

    Play film;
    MadeUpSink sound_of_film(film.server);
    REQUIRE(sound_of_film.open({kRate, 1}));
    film.sound.watch_film(&sound_of_film);
    film.run(1s);
    sound_of_film.queue(std::vector<std::uint8_t>(kRate, 0x80));
    film.server.plays = false;
    film.sound.device_gone();
    film.run(10s);
    CHECK(film.server.connections == 1);
    sound_of_film.close();  // the end of the film
    film.run(5s);
    CHECK(film.server.connections == 2);
}

TEST_CASE("game sound: a film whose chosen device was pulled out gets a new connection (#1875)", "[app][audio]") {
    for (const bool there : {true, false}) {  // the film stands on another device than the one that went, or on it
        CAPTURE(there);
        Play p;
        app::SoundSystem system = p.system();
        system.choose = [](const std::string&, bool) {};
        system.lost = [there] { return !there; };
        app::GameSound sound{p.files.get(), system, 100, 100};
        sound.choose_device("Headphones");
        MadeUpSink film(p.server);
        REQUIRE(film.open({kRate, 1}));
        sound.watch_film(&film);
        film.queue(std::vector<std::uint8_t>(kRate * 60, 0x80));
        const auto run = [&](int ticks) {
            for (int i = 0; i < ticks; ++i) {
                p.server.now += kTick;
                film.queued -= std::min(film.queued, std::size_t{440});  // SDL plays into nothing
                sound.tick();
            }
        };
        run(20);
        CHECK(p.server.connections == 1);
        sound.device_gone();
        run(100);
        CHECK(p.server.connections == (there ? 1 : 2));
        CHECK(sound.take_reconnected() != there);  // the film is told to take its sound up
        CHECK(film.is_open == there);
    }
}

TEST_CASE("game sound: on Linux it looks once a second for another default device (#1879)", "[app][audio]") {
    Play p;
    app::SoundSystem system = p.system();
    int looks = 0;
    system.choose = [&looks](const std::string& name, bool at_once) { looks += name.empty() && at_once ? 1 : 0; };
    for (const bool linux_server : {true, false}) {  // on Windows SDL says it
        CAPTURE(linux_server);
        if (!linux_server) {
            system.drop = nullptr;
        }
        looks = 0;
        app::GameSound sound{p.files.get(), system, 100, 100};
        for (int i = 0; i < 100; ++i) {  // five and a half seconds
            sound.pass(kTick);
        }
        CHECK(looks == (linux_server ? 5 : 0));
    }
}

TEST_CASE("game sound: a server that hangs is never asked by the game itself, which stays silent (#1579)",
          "[app][audio]") {
    Play p;
    p.run(1s);
    p.server.connected = p.server.plays = false;  // what the program holds is dead
    p.server.hangs = true;
    p.run(10s);
    p.game.follow_screen("tactical");
    p.game.effect(audio::Effect::click);
    for (int i = 0; i < 2000; ++i) {
        p.server.now += kTick;
        p.game.tick();
    }
    CHECK_FALSE(p.server.frozen);
    CHECK(p.server.connections == 1);
    p.server.hangs = false;  // it goes on
    p.run(5s);
    CHECK(p.server.connections == 2);
    CHECK(p.game.current_track() != 0);
    CHECK(p.music_queue() > 0);
}

TEST_CASE("game sound: a device that the system names late is tried again (#1579)", "[app][audio]") {
    for (const bool track : {true, false}) {
        CAPTURE(track);
        Play p;
        p.run(1s);
        p.server.plays = p.server.default_named = false;
        p.sound.device_gone();
        p.run(2100ms);
        if (!track) {
            p.game.follow_screen("tactical");  // cannot start now
        }
        p.run(1s);
        CHECK(p.music_queue() == 0);
        p.server.default_named = true;
        p.run(9s);
        CHECK(p.game.current_track() != 0);
        CHECK(p.music_queue() > 0);
    }
}

TEST_CASE("game sound: a server that starts after the game gets its music (#2166)", "[app][audio]") {
    Play p;
    p.server.answers = false;
    p.run(5s);  // the menu asks for its music and nobody clicks
    CHECK(p.server.connections == 0);
    p.server.answers = true;
    p.run(70s);
    CHECK(p.server.connections == 1);
    CHECK(p.game.current_track() != 0);
    CHECK(p.music_queue() > 0);
}

TEST_CASE("game sound: files that changed while the connection was dead count with the new one (#2170)",
          "[app][audio]") {
    Play p;
    p.run(1s);
    p.server.plays = p.server.answers = false;
    p.sound.device_gone();
    p.run(3s);
    auto list = std::make_shared<audio::OwnSounds>();
    const auto open = [] {
        const auto file = std::make_shared<formats::MemorySource>("own", test::wav({.rate = 44100, .seconds = 90.0}));
        const auto sound = audio::OwnSound::open(file, true);
        return audio::OwnSounds::Opened{.sound = sound ? *sound : nullptr};
    };
    for (std::uint16_t track = 1; track <= 3; ++track) {
        list->music[track] = {.mark = "a", .open = open};
    }
    p.sound.set_own_sounds(list);
    p.server.answers = true;
    p.run(20s);
    REQUIRE(p.server.connections == 2);
    // The made-up sink takes bytes at the rate of the game's own; the file's are floating point numbers, never 8 bit
    // ones.
    CHECK(p.server.sinks.front()->format.kind == audio::SampleKind::f32);
    CHECK(p.server.sinks.front()->format.rate == 44100);
}

TEST_CASE("game sound: rooms and music from behind are not asked of a dead connection (#2170)", "[app][audio]") {
    Play p;
    app::SoundSystem system = p.system();
    std::vector<float> rooms;
    int rear = 0;
    system.room = [&rooms](audio::Room, float strength) { rooms.push_back(strength); };
    system.music_to_rear = [&rear](std::optional<audio::Listening>) { ++rear; };
    app::GameSound sound{p.files.get(), system, 100, 100};
    REQUIRE(sound.start_music(1, true));
    sound.device_gone();
    p.server.answers = false;
    const auto run = [&](int ticks) {
        for (int i = 0; i < ticks; ++i) {
            p.server.now += kTick;
            for (MadeUpSink* const s : p.server.sinks) {  // the device takes the sound, else it counts as dead again
                if (p.server.plays && s->is_open) {
                    s->queued -= std::min(s->queued, static_cast<std::size_t>(kTick.count()) * kRate / 1000);
                }
            }
            sound.tick();
        }
    };
    run(60);  // the server is asked for and says no
    sound.set_rooms(1.0F);
    sound.enter_room(audio::Room::hall);
    sound.music_to_rear(audio::Listening::surround_51);
    CHECK(rooms.empty());
    CHECK(rear == 0);
    p.server.answers = true;
    run(200);
    CHECK(rooms == std::vector<float>{1.0F});
    CHECK(rear == 1);
}

TEST_CASE("game sound: less hiss switched while the connection is dead asks no device (#2170)", "[app][audio]") {
    Play p;
    p.run(1s);
    p.server.plays = p.server.answers = false;
    p.sound.device_gone();
    p.run(3s);  // the server is asked for and says no
    p.server.connected = false;
    p.server.hangs = true;  // whoever opens a device now stands with it
    p.sound.set_features({.clean = true});
    CHECK_FALSE(p.server.frozen);
}

TEST_CASE("game sound: a server that starts very late is asked again within seconds (#2166)", "[app][audio]") {
    Play p;
    p.server.answers = false;
    p.run(250s);
    CHECK(p.server.connections == 0);
    p.server.answers = true;
    p.run(15s);
    CHECK(p.server.connections == 1);
    CHECK(p.music_queue() > 0);
}

TEST_CASE("game sound: a listed file that cannot be opened is no piece that can be played (#2168)", "[app][audio]") {
    Play p;
    constexpr std::uint16_t kNotInData = 30;
    auto list = std::make_shared<audio::OwnSounds>();
    list->music[kNotInData] = {.mark = "a", .open = [] { return audio::OwnSounds::Opened{}; }};
    p.sound.set_own_sounds(list);
    CHECK_FALSE(p.sound.has_track(kNotInData));
    CHECK(p.sound.has_track(1));
}
