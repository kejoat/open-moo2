// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game's music and effects on the sound library's silent driver, with made-up sounds: what waits for the end of a
// sound gets it (#1646). Nothing is heard, no game data.
#include "../../src/app/src/game_sound.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "../formats/lbx_builder.hpp"
#include "../formats/text_builder.hpp"
#include "../platform/silent_device.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/audio/placed_sound.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/platform/spatial_mixer.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint32_t kRate = 22050;  // that of nearly every sound of the game

// Silence that lasts so many milliseconds.
formats::Bytes sound(std::uint32_t millis) {
    return test::make_wav(1, kRate, 8, std::size_t{kRate} * millis / 1000);
}

// This effect can be seen playing also when the machine is busy (#2435), and its end can be waited for.
constexpr std::uint8_t kSeconds = 40;

// A data folder with made-up music and effects: entry 1 of the effects lasts, kSeconds a little, all others are short.
content::DataFiles data() {
    const std::filesystem::path dir = test::unique_root("openmoo2-game-sound");
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    test::write_galaxy_file(dir / "STREAM.LBX", test::make_lbx(std::vector<formats::Bytes>(11, sound(3000))));
    test::write_galaxy_file(dir / "STREAMHD.LBX", test::make_lbx(std::vector<formats::Bytes>(21, sound(1500))));
    std::vector<formats::Bytes> effects(42, sound(150));
    effects[1] = sound(60000);
    effects[kSeconds] = sound(3000);
    test::write_galaxy_file(dir / "SOUND.LBX", test::make_lbx(effects));
    return content::DataFiles(dir);
}

// A device that can be taken away; it plays nothing.
struct FakeDevice final : audio::AudioSink {
    explicit FakeDevice(const bool& there, std::vector<int>* heard = nullptr) : there_(there), heard_(heard) {}
    [[nodiscard]] bool open(const audio::PcmFormat&) override {
        opened_ = there_;
        return opened_;
    }
    void queue(std::span<const std::uint8_t> s) override { queued_ += s.size(); }
    [[nodiscard]] std::size_t queued_bytes() const override { return queued_; }
    [[nodiscard]] bool is_clock() const noexcept override { return opened_; }
    void close() override {
        opened_ = false;
        queued_ = 0;
    }
    bool set_gain(int percent) noexcept override {
        if (heard_ != nullptr && (heard_->empty() || heard_->back() != percent)) {
            heard_->push_back(percent);
        }
        return true;
    }

private:
    const bool& there_;
    std::vector<int>* heard_;  // every volume it was given, in percent
    bool opened_ = false;
    std::size_t queued_ = 0;
};

// A device that writes down what comes to it; nothing is played, and a sound ends when the test says so.
struct Heard {
    struct Sink : audio::AudioSink {
        [[nodiscard]] bool open(const audio::PcmFormat& f) override {
            format = f;
            opened = !refuses;
            refused += f.rate == 0 || f.channels == 0 ? 1 : 0;
            samples.clear();
            return opened;
        }
        void queue(std::span<const std::uint8_t> s) override { samples.insert(samples.end(), s.begin(), s.end()); }
        [[nodiscard]] std::size_t queued_bytes() const override { return samples.size(); }
        [[nodiscard]] bool is_clock() const noexcept override { return opened; }
        void close() override {
            opened = false;
            samples.clear();
        }
        bool set_gain(int percent) noexcept override {
            gain = percent;
            return true;
        }
        audio::PcmFormat format{};
        bool opened = false;
        bool refuses = false;  // no device
        int refused = 0;       // formats that the sound library would refuse
        int gain = -1;
        std::vector<std::uint8_t> samples{};
    };
    // One that works out places itself, as the library does.
    struct Placing final : Sink {
        [[nodiscard]] bool open_at(const audio::PcmFormat& f, const audio::EffectPlace& at) override {
            place = at;
            return Sink::open(f);
        }
        [[nodiscard]] bool open(const audio::PcmFormat& f) override {
            place.reset();
            return Sink::open(f);
        }
        std::optional<audio::EffectPlace> place{};
    };
    std::vector<Sink*> sinks{};  // in the order they were asked for: the music first
    [[nodiscard]] app::SoundSystem system(std::size_t voices = app::kClassicVoices) {
        return {.stream =
                    [this] {
                        auto sink = std::make_unique<Sink>();
                        sinks.push_back(sink.get());
                        return sink;
                    },
                .voices = voices};
    }
    // Sinks that sound now, but the music.
    [[nodiscard]] std::vector<const Sink*> effects() const {
        std::vector<const Sink*> out;
        for (std::size_t i = 1; i < sinks.size(); ++i) {
            if (!sinks[i]->samples.empty()) {
                out.push_back(sinks[i]);
            }
        }
        return out;
    }
};

}  // namespace

TEST_CASE("game sound: a fade lasts as long at every rate of the pictures (#1674)", "[app][audio]") {
    using namespace std::chrono_literals;
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    const bool there = true;
    for (const std::chrono::microseconds picture : {4167us, 6944us, 16667us, 33333us}) {  // 240, 144, 60, 30 a second
        CAPTURE(picture.count());
        app::GameSound out(&files, {.stream = [&there] { return std::make_unique<FakeDevice>(there); }}, 100, 100);
        REQUIRE(out.start_music(1, true));
        std::chrono::microseconds time{0};
        const auto wait_for = [&](int level) {
            const auto from = time;
            while (out.music_level() != level && time - from < 5s) {
                out.pass(picture);
                time += picture;
            }
            return time - from;
        };
        const auto near = [&](std::chrono::microseconds took, int steps) {
            const std::chrono::microseconds wanted = steps * 54'925us;
            return took >= wanted && took < wanted + 2 * picture;
        };
        CHECK(near(wait_for(100), 4));
        for (int n = 0; n < 50; ++n) {
            out.pass(picture);
        }
        REQUIRE(out.start_music(8, true));
        CHECK(near(wait_for(6), 4));    // 127, 97, 67, 37, 7 of 127
        CHECK(near(wait_for(100), 5));  // one step to silence, four up
    }
    // A picture that lasts two seconds (a window held at its title bar) ends the way at once.
    app::GameSound out(&files, {.stream = [&there] { return std::make_unique<FakeDevice>(there); }}, 100, 100);
    REQUIRE(out.start_music(1, true));
    out.pass(2s);
    CHECK(out.music_level() == 100);
}

TEST_CASE("game sound: a change at half volume gives the device 63, 33 and 3 of 127, then 30 and 50 percent (#1674)",
          "[app][audio]") {
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    const bool there = true;
    std::vector<int> heard;
    app::GameSound out(&files, {.stream = [&] { return std::make_unique<FakeDevice>(there, &heard); }}, 50, 0);
    const auto pass = [&out] {
        for (int n = 0; n < 60; ++n) {
            out.pass(std::chrono::microseconds{16'667});
        }
    };
    REQUIRE(out.start_music(1, true));
    pass();
    heard.clear();
    REQUIRE(out.start_music(8, true));
    pass();
    CHECK(heard == std::vector<int>{26, 3, 0, 30, 50});  // 33 and 3 of 127 in percent
}

TEST_CASE("game sound: the music is back when a device comes that was gone during a change (#1674)", "[app][audio]") {
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    bool there = true;
    app::GameSound out(&files, {.stream = [&there] { return std::make_unique<FakeDevice>(there); }}, 100, 100);
    audio::GameAudio music(out, [](unsigned) { return 0U; });
    const auto pass = [&out] {
        for (int n = 0; n < 60; ++n) {
            out.pass(std::chrono::microseconds{16'667});
        }
    };
    music.request_music(audio::MusicCue::background);
    pass();
    CHECK(out.music_level() == 100);
    there = false;  // the running stream does not notice
    music.request_music(audio::MusicCue::ship_design);
    pass();
    CHECK_FALSE(out.music_playing());
    there = true;
    music.device_came();
    CHECK(out.music_playing());
    CHECK(music.current_track() == 8);
    pass();
    CHECK(out.music_level() == 100);
    music.device_came();  // another one: it goes on
    CHECK(out.music_level() == 100);
}

TEST_CASE("game sound: background music follows when the jingle of the science room is over", "[app][audio]") {
    const test::SilentDevice device;
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    app::GameSound out(&files, false, 100, 100);
    audio::GameAudio music(out, [](unsigned) { return 0U; });
    music.request_music(audio::MusicCue::science);
    const audio::TrackId jingle = music.current_track();
    REQUIRE(jingle != 0);
    CHECK(out.music_playing());
    CHECK(test::wait_until([&] {
        music.tick();
        return music.current_track() != jingle;
    }));
    CHECK(music.current_cue() == audio::MusicCue::background);
    CHECK(out.music_playing());
}

TEST_CASE("game sound: a change of the music goes down first, then the next track comes up (#1674)", "[app][audio]") {
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    for (const int volume : {50, 100}) {
        CAPTURE(volume);
        app::GameSound out(&files, true, volume, volume);
        const auto levels = [&out](int ticks) {  // every level that is heard for a while
            std::vector<int> seen{out.music_level()};
            for (int n = 0; n < ticks; ++n) {
                out.tick();
                if (out.music_level() != seen.back()) {
                    seen.push_back(out.music_level());
                }
            }
            return seen;
        };
        REQUIRE(out.start_music(1, true));
        const std::vector<int> up = volume == 50 ? std::vector<int>{0, 30, 50} : std::vector<int>{0, 30, 59, 88, 100};
        CHECK(levels(60) == up);
        // Another track: the old one in steps of 30 of 127 to silence (63, 33, 3 at half volume, as measured in the
        // original), then the new one up again in percent.
        REQUIRE(out.start_music(8, true));
        CHECK(out.music_playing());
        CHECK(out.music_level() == volume);
        std::vector<int> change = volume == 50 ? std::vector<int>{50, 26, 3} : std::vector<int>{100, 77, 53, 30, 6};
        change.insert(change.end(), up.begin(), up.end());
        CHECK(levels(60) == change);
        // The volume is changed while it stands, and while it goes down.
        out.set_volumes(20, 20);
        CHECK(out.music_level() == 20);
        out.set_volumes(volume, volume);
        // Before a film: down in steps of 25 of 127, and nothing after it.
        out.stop_music();
        CHECK_FALSE(out.music_playing());
        const std::vector<int> stop =
            volume == 50 ? std::vector<int>{50, 30, 11, 0} : std::vector<int>{100, 81, 61, 41, 22, 2, 0};
        CHECK(levels(60) == stop);
        // A track asked for on that way still comes; without a track there is silence.
        REQUIRE(out.start_music(1, true));
        CHECK(levels(60) == up);
        out.stop_music();
        out.tick();
        REQUIRE(out.start_music(8, true));
        CHECK(out.music_playing());
        CHECK(levels(120).back() == volume);
        CHECK_FALSE(out.start_music(99, true));
        CHECK_FALSE(out.music_playing());
        // Switched off: at once.
        REQUIRE(out.start_music(1, true));
        CHECK(levels(120).back() == volume);
        out.set_volumes(0, 0);
        out.stop_music();
        CHECK(out.music_level() == 0);
    }
}

TEST_CASE("game sound: an effect takes a channel that is free, not one that still sounds", "[app][audio]") {
    const test::SilentDevice device;
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    app::GameSound out(&files, false, 100, 100);
    REQUIRE(out.play_effect(1, 0));
    // As many short ones as there are channels, each after the one before.
    for (std::uint8_t k = 0; k < app::kClassicVoices; ++k) {
        const auto entry = static_cast<std::uint8_t>(10 + k);
        REQUIRE(out.play_effect(entry, 0));
        CHECK(test::wait_until([&] { return !out.effect_playing(entry); }));
    }
    CHECK(out.effect_playing(1));
    out.stop_effects();
    CHECK_FALSE(out.effect_playing(1));
}

TEST_CASE("game sound: music, effects, clicks and a film each have their volume, at once (#1873)", "[app][audio]") {
    using namespace std::chrono_literals;
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    Heard heard;
    app::GameSound out(&files, heard.system(), audio::Volumes{.music = 80, .effects = 60, .clicks = 20, .films = 70});
    Heard::Sink film;
    out.watch_film(&film);
    CHECK(film.gain == 70);
    REQUIRE(out.start_music(1, true));
    out.pass(2s);
    REQUIRE(out.play_effect(1, 0));   // an effect
    REQUIRE(out.play_effect(41, 0));  // a click
    CHECK(heard.sinks[0]->gain == 80);
    REQUIRE(heard.effects().size() == 2);
    CHECK(heard.effects()[0]->gain == 60);
    CHECK(heard.effects()[1]->gain == 20);
    // While they sound.
    out.set_volumes({.music = 40, .effects = 30, .clicks = 10, .films = 0});
    CHECK(heard.sinks[0]->gain == 40);
    CHECK(heard.effects()[0]->gain == 30);
    CHECK(heard.effects()[1]->gain == 10);
    CHECK(film.gain == 0);
    // The settings make them: one over all, and Classic with the original's two.
    ComfortSettings stored;
    stored.master_volume = 50;
    stored.effects_volume = 80;
    stored.films_volume = 20;
    CHECK(app::volumes_of(effective_comfort_settings(stored, false)) ==
          audio::Volumes{.music = 50, .effects = 40, .clicks = 40, .films = 10});
    CHECK(app::volumes_of(effective_comfort_settings(stored, true)) == audio::Volumes::two(50, 80));
}

TEST_CASE("game sound: in the background everything goes down softly and comes back as it was (#1874)",
          "[app][audio]") {
    using namespace std::chrono_literals;
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    Heard heard;
    app::GameSound out(&files, heard.system(), audio::Volumes{.music = 80, .effects = 60, .clicks = 20, .films = 40});
    Heard::Sink film;
    out.watch_film(&film);
    REQUIRE(out.start_music(1, true));
    out.pass(2s);
    REQUIRE(out.play_effect(1, 0));
    const auto gains = [&] { return std::array{heard.sinks[0]->gain, heard.effects()[0]->gain, film.gain}; };
    REQUIRE(gains() == std::array{80, 60, 40});
    out.set_away(true);
    int last = 80;
    for (int n = 0; n < 5; ++n) {  // 50 ms each: no step is a jump
        out.pass(50ms);
        CHECK(gains()[0] == last - 16);
        last = gains()[0];
    }
    CHECK(gains() == std::array{0, 0, 0});
    // Everything goes on in silence: a new effect, a volume that changes, a change of the music.
    REQUIRE(out.play_effect(41, 0));
    CHECK(heard.effects()[1]->gain == 0);
    out.set_volumes({.music = 100, .effects = 50, .clicks = 30, .films = 40});
    CHECK(gains() == std::array{0, 0, 0});
    REQUIRE(out.start_music(8, true));
    out.pass(2s);
    out.pass(2s);
    CHECK(out.music_playing());
    CHECK(heard.sinks[0]->opened);
    CHECK(heard.sinks[0]->gain == 0);
    out.set_away(false);
    out.pass(125ms);
    CHECK(gains() == std::array{50, 25, 20});
    out.pass(125ms);
    CHECK(gains() == std::array{100, 50, 40});
    CHECK(heard.effects()[1]->gain == 30);
}

TEST_CASE("game sound: Classic never falls silent in the background (#1874)", "[app][audio][classic]") {
    ComfortSettings stored;
    stored.background_mute = true;
    CHECK(effective_comfort_settings(stored, false).background_mute);
    CHECK_FALSE(effective_comfort_settings(stored, true).background_mute);
    CHECK_FALSE(default_comfort_settings().background_mute);
}

TEST_CASE("game sound: the Remake lets 32 effects sound at once, Classic four (#1876)", "[app][audio][classic]") {
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    CHECK(app::sound_of_player(true, true).voices == 4);
    CHECK(app::sound_of_player(true, false).voices == 32);
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        const std::size_t voices = app::sound_of_player(true, classic).voices;
        Heard heard;
        app::GameSound out(&files, heard.system(voices), 100, 100);
        CHECK(heard.sinks.size() == 1 + voices);
        for (std::size_t n = 1; n <= voices; ++n) {
            REQUIRE(out.play_effect(static_cast<std::uint8_t>(n), 0));
            CHECK(heard.effects().size() == n);  // none is cut
        }
        // One more takes the place of the one that has sounded longest.
        CHECK(out.effect_playing(1));
        REQUIRE(out.play_effect(41, 0));
        CHECK(heard.effects().size() == voices);
        CHECK(out.effect_playing(41));
        CHECK_FALSE(out.effect_playing(1));
        CHECK(out.effect_playing(2));
        // The third ends by itself: its voice is taken, all others go on.
        heard.sinks[3]->samples.clear();
        REQUIRE(out.play_effect(40, 0));
        CHECK(out.effect_playing(2));
        CHECK(out.effect_playing(41));
        CHECK(out.effect_playing(4));
        out.stop_effects();
        CHECK_FALSE(out.effect_playing(2));
        for (const Heard::Sink* const rest : heard.effects()) {  // the Remake lets them fall within 10 ms
            CHECK_FALSE(classic);
            CHECK(rest->samples.size() <= kRate / 100);
        }
    }
}

TEST_CASE("game sound: with the soft change both tracks overlap and stay about as loud as one (#1877)",
          "[app][audio]") {
    using namespace std::chrono_literals;
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    Heard heard;
    app::GameSound out(&files, heard.system(), 100, 100);
    out.set_features({.crossfade = true});
    REQUIRE(out.start_music(1, true));
    out.pass(2s);
    CHECK(out.music_level() == 100);
    CHECK(heard.sinks.size() == 1 + app::kClassicVoices);
    REQUIRE(out.start_music(8, true));
    REQUIRE(heard.sinks.size() == 2 + app::kClassicVoices);  // a second one for the music
    const Heard::Sink& old = *heard.sinks.front();
    const Heard::Sink& next = *heard.sinks.back();
    CHECK(old.gain == 100);
    CHECK(next.gain == 0);
    CHECK(next.opened);
    int before_old = 100;
    int before_next = 0;
    for (int n = 0; n < 23; ++n) {  // 50 ms each, 1.2 s in all
        out.pass(50ms);
        CAPTURE(n, old.gain, next.gain);
        CHECK(old.opened);
        CHECK(old.gain <= before_old);
        CHECK(next.gain >= before_next);
        CHECK(before_old - old.gain <= 8);  // no jumps
        CHECK(next.gain - before_next <= 8);
        const int power = old.gain * old.gain + next.gain * next.gain;
        CHECK(power > 9500);
        CHECK(power < 10500);
        before_old = old.gain;
        before_next = next.gain;
    }
    out.pass(50ms);
    CHECK_FALSE(old.opened);
    CHECK(next.gain == 100);
    // Back within the way, and a volume that changes on it.
    REQUIRE(out.start_music(1, true));
    out.pass(600ms);
    REQUIRE(out.start_music(8, true));
    out.set_volumes(50, 50);
    out.pass(600ms);
    CHECK(out.music_level() == 36);  // 63 of 127 at half volume, times the sine of 45 degrees, rounded up
    // Before a film all of them are silent soon.
    out.stop_music();
    CHECK_FALSE(out.music_playing());
    out.pass(250ms);
    out.pass(250ms);
    CHECK(std::ranges::none_of(heard.sinks, [](const Heard::Sink* s) { return s->opened; }));
    // From silence a track comes as always, and without the switch one waits for the other.
    REQUIRE(out.start_music(1, true));
    out.pass(2s);
    out.set_features({});
    REQUIRE(out.start_music(8, true));
    CHECK(std::ranges::count_if(heard.sinks, [](const Heard::Sink* s) { return s->opened; }) == 1);
    CHECK(out.music_level() == 50);
}

TEST_CASE("game sound: with the soft change the track after a jingle begins before its end (#1877)", "[app][audio]") {
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    // Silent runs count the ticks of the screen: three seconds of music.
    const auto ticks_until_over = [&files](bool crossfade) {
        app::GameSound out(&files, true, 100, 100);
        out.set_features({.crossfade = crossfade});
        REQUIRE(out.start_music(1, false));
        int n = 0;
        while (out.music_playing() && n < 1000) {
            out.tick();
            ++n;
        }
        return n;
    };
    const int whole = ticks_until_over(false);
    const int soft = ticks_until_over(true);
    CHECK(whole > 0);
    CHECK(soft < whole * 2 / 3);
    CHECK(soft > whole / 2);
}

TEST_CASE("game sound: the music steps back for a blast and comes again, if the player wants it (#1877)",
          "[app][audio]") {
    using namespace std::chrono_literals;
    content::DataFiles files = data();  // every effect but the first lasts 150 ms
    REQUIRE(files.error().empty());
    CHECK(audio::music_steps_back_for(24));
    CHECK(audio::music_steps_back_for(66));
    CHECK(audio::music_steps_back_for(51));
    CHECK_FALSE(audio::music_steps_back_for(41));
    CHECK_FALSE(audio::music_steps_back_for(38));  // a hit on a shield: too many of them
    for (const bool wanted : {false, true}) {
        CAPTURE(wanted);
        Heard heard;
        app::GameSound out(&files, heard.system(), 80, 100);
        out.set_features({.ducking = wanted});
        REQUIRE(out.start_music(1, true));
        out.pass(2s);
        REQUIRE(out.play_effect(41, 0));  // a click changes nothing
        out.pass(50ms);
        CHECK(heard.sinks[0]->gain == 80);
        REQUIRE(out.play_effect(24, 0));
        std::vector<int> gains{80};
        for (int n = 0; n < 40; ++n) {
            out.pass(50ms);
            gains.push_back(heard.sinks[0]->gain);
        }
        CHECK(gains.back() == 80);
        const auto lowest = std::ranges::min_element(gains);
        if (!wanted) {
            CHECK(*lowest == 80);
            continue;
        }
        CHECK(*lowest == 36);
        CHECK(lowest - gains.begin() == 3);  // down in an eighth of a second
        CHECK(std::is_sorted(lowest, gains.end()));
        CHECK(gains[10] < 70);  // and slowly up
        CHECK(heard.effects().front()->gain == 100);
    }
}

TEST_CASE("game sound: Classic has neither the soft change nor music that steps back (#1877)",
          "[app][audio][classic]") {
    ComfortSettings stored;
    CHECK(app::features_of(effective_comfort_settings(stored, false)) == app::SoundFeatures{});  // off at first
    stored.music_crossfade = stored.music_ducking = true;
    CHECK(app::features_of(effective_comfort_settings(stored, false)).crossfade);
    CHECK(app::features_of(effective_comfort_settings(stored, false)).ducking);
    CHECK(app::features_of(effective_comfort_settings(stored, true)) == app::SoundFeatures{});
}

TEST_CASE("game sound: the chosen device is taken at once, and the music comes back with a device (#1875)",
          "[app][audio]") {
    using namespace std::chrono_literals;
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    Heard heard;
    app::SoundSystem system = heard.system();
    std::vector<std::string> asked;
    bool there = true;
    system.choose = [&](const std::string& name, bool at_once) {
        CHECK(at_once);
        asked.push_back(name);
        if (!there) {  // no device takes the sounds
            heard.sinks[0]->close();
        }
    };
    app::GameSound out(&files, system, 100, 100);
    out.choose_device("");
    CHECK(asked.empty());  // the default is there from the beginning
    REQUIRE(out.start_music(1, true));
    out.pass(2s);
    const std::size_t queued = heard.sinks[0]->samples.size();
    out.choose_device("Headphones");
    out.choose_device("Headphones");
    CHECK(asked == std::vector<std::string>{"Headphones"});
    CHECK(heard.sinks[0]->samples.size() == queued);
    CHECK(out.music_playing());
    there = false;  // pulled out, and no other one
    out.device_gone();
    CHECK(asked.back() == "Headphones");
    CHECK_FALSE(heard.sinks[0]->opened);
    CHECK(out.music_playing());
    out.pass(100ms);
    there = true;
    out.device_came();
    CHECK(heard.sinks[0]->opened);
    CHECK_FALSE(heard.sinks[0]->samples.empty());
    CHECK(out.music_level() == 100);
    CHECK(heard.sinks[0]->gain == 100);
    // Classic has no such choice.
    CHECK_FALSE(app::sound_of_player(true, true).choose);
    CHECK_FALSE(app::sound_of_player(false, true).choose);
    ComfortSettings stored;
    stored.sound_device = "Headphones";
    stored.speakers = Speakers::surround_71;
    CHECK(effective_comfort_settings(stored, false).sound_device == "Headphones");
    CHECK(effective_comfort_settings(stored, true).sound_device.empty());
    CHECK(effective_comfort_settings(stored, true).speakers == Speakers::automatic);
}

TEST_CASE("game sound: less hiss is switched while the music plays, and effects have it too (#1881)", "[app][audio]") {
    using namespace std::chrono_literals;
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    Heard heard;
    app::GameSound out(&files, heard.system(), 100, 100);
    REQUIRE(out.start_music(1, true));  // three seconds of silence, over and over
    out.pass(2s);
    const Heard::Sink& music = *heard.sinks[0];
    CHECK(music.format == audio::PcmFormat{kRate, 1});
    out.set_features({.clean = true});
    CHECK(music.format == audio::PcmFormat{48000, 1, audio::SampleKind::f32});
    CHECK(music.gain == 100);
    CHECK(out.music_level() == 100);
    // The lead grows from a second to a minute without a pass that takes long.
    const auto seconds = [&music] {
        return static_cast<double>(music.samples.size()) / static_cast<double>(music.format.bytes_per_second());
    };
    CHECK(seconds() >= 0.9);
    CHECK(seconds() < 2.0);
    const double before = seconds();
    out.pass(16ms);
    CHECK(seconds() > before);
    CHECK(seconds() < before + 0.5);
    for (int n = 0; n < 300; ++n) {
        out.pass(16ms);
    }
    CHECK(seconds() > 59.0);
    CHECK(seconds() < 62.0);
    REQUIRE(out.play_effect(24, 0));  // 150 ms
    const Heard::Sink& effect = *heard.effects().front();
    CHECK(effect.format == audio::PcmFormat{48000, 1, audio::SampleKind::f32});
    const std::size_t whole = effect.samples.size();
    CHECK(whole / sizeof(float) >= 7198);
    CHECK(whole / sizeof(float) <= 7201);
    out.fade_effect(24);
    CHECK(effect.samples.size() <= whole);
    CHECK(effect.samples.size() % sizeof(float) == 0);
    REQUIRE(out.play_effect(24, 2500));  // faster
    CHECK(heard.effects().back()->samples.size() < whole);
    out.set_features({});
    CHECK(music.format == audio::PcmFormat{kRate, 1});
    // A track without a loop ends as before.
    out.set_features({.clean = true});
    REQUIRE(out.start_music(8, false));
    for (int n = 0; n < 12; ++n) {
        out.pass(500ms);
    }
    CHECK(out.music_playing());
    heard.sinks[0]->samples.clear();
    out.pass(16ms);
    CHECK_FALSE(out.music_playing());
}

TEST_CASE("game sound: Classic gets the samples of the archives as they are, whatever is set (#1873 to #1882)",
          "[app][audio][classic]") {
    using namespace std::chrono_literals;
    // Sounds with a pattern, so that every byte is known.
    const std::filesystem::path dir = test::unique_root("openmoo2-game-sound-classic");
    std::filesystem::create_directories(dir);
    formats::Bytes wave = sound(400);
    std::vector<std::uint8_t> pattern(std::size_t{kRate} * 400 / 1000);
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        pattern[i] = static_cast<std::uint8_t>(i * 7 + i / 256);
        wave[wave.size() - pattern.size() + i] = pattern[i];
    }
    test::write_galaxy_file(dir / "STREAM.LBX", test::make_lbx(std::vector<formats::Bytes>(11, wave)));
    test::write_galaxy_file(dir / "SOUND.LBX", test::make_lbx(std::vector<formats::Bytes>(42, wave)));
    content::DataFiles files(dir);
    REQUIRE(files.error().empty());
    ComfortSettings stored;
    stored.master_volume = 30;
    stored.clicks_volume = 10;
    stored.films_volume = 0;
    stored.background_mute = stored.music_crossfade = stored.music_ducking = stored.clean_sound = stored.music_rear =
        true;
    stored.music_choice = MusicChoice::all;
    stored.speakers = Speakers::headphones;
    const ComfortSettings in_use = effective_comfort_settings(stored, true);
    Heard heard;
    app::GameSound out(&files, heard.system(app::sound_of_player(true, true).voices), app::volumes_of(in_use));
    out.set_features(app::features_of(in_use));
    out.listen(app::listening_of(in_use));
    out.set_rooms(app::rooms_of(in_use));
    out.set_away(in_use.background_mute);
    REQUIRE(out.start_music(1, true));
    const Heard::Sink& music = *heard.sinks[0];
    std::vector<int> gains{music.gain};
    for (int n = 0; n < 4; ++n) {
        out.pass(54'925us);
        gains.push_back(music.gain);
    }
    CHECK(gains == std::vector<int>{0, 30, 50, 50, 50});  // up in steps of 30 to the original's half
    CHECK(music.format == audio::PcmFormat{kRate, 1});
    REQUIRE(music.samples.size() >= std::size_t{kRate} * 59);
    bool same = true;
    for (std::size_t i = 0; i < music.samples.size(); ++i) {
        same = same && music.samples[i] == pattern[i % pattern.size()];
    }
    CHECK(same);
    REQUIRE(out.play_effect(24, 0));
    REQUIRE(out.play_effect(41, -2500));
    CHECK(music.gain == 50);  // the music does not step back
    CHECK(heard.effects()[0]->samples == pattern);
    CHECK(heard.effects()[0]->gain == 50);
    CHECK(heard.effects()[1]->samples == pattern);
    CHECK(heard.effects()[1]->format == audio::PcmFormat{kRate - 2500, 1});
    CHECK(heard.effects()[1]->gain == 50);
    // A battle says where a sound happens; Classic does not listen (#1878).
    audio::GameAudio battle(out, 1U);
    battle.set_places(in_use.sound_places);
    battle.order({.effect = audio::Effect::beam_2, .place = audio::EffectPlace{.across = 90, .away = 20}});
    REQUIRE(heard.effects().size() == 3);
    CHECK(heard.effects()[2]->samples == pattern);
    CHECK(heard.effects()[2]->format == audio::PcmFormat{kRate, 1});
    // A change: one after the other, on the one stream.
    REQUIRE(out.start_music(8, true));
    gains = {music.gain};
    for (int n = 0; n < 5; ++n) {
        out.pass(54'925us);
        gains.push_back(music.gain);
    }
    CHECK(gains == std::vector<int>{50, 26, 3, 0, 30, 50});
    CHECK(heard.sinks.size() == 5);
}

TEST_CASE("game sound: choosing another device starts the music that had none (#1875)", "[app][audio]") {
    using namespace std::chrono_literals;
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    for (const bool played : {false, true}) {  // it could not start, or its stream was closed
        CAPTURE(played);
        Heard heard;
        app::SoundSystem system = heard.system();
        system.choose = [&heard](const std::string& name, bool /*at_once*/) {
            heard.sinks[0]->refuses = name == "taken";
            if (heard.sinks[0]->refuses) {
                heard.sinks[0]->close();
            }
        };
        app::GameSound out(&files, system, 100, 100);
        audio::GameAudio music(out, [](unsigned) { return 0U; });
        ComfortSettings in_use = effective_comfort_settings({}, false);
        app::take_sound_settings(out, music, in_use);
        heard.sinks[0]->refuses = !played;
        music.follow_screen("galaxy-map");
        out.pass(2s);
        CHECK(heard.sinks[0]->opened == played);
        if (played) {
            in_use.sound_device = "taken";
            app::take_sound_settings(out, music, in_use);
            CHECK_FALSE(heard.sinks[0]->opened);
        }
        in_use.sound_device = "Headphones";
        app::take_sound_settings(out, music, in_use);
        music.follow_screen("galaxy-map");
        out.pass(2s);
        CHECK(heard.sinks[0]->opened);
        CHECK_FALSE(heard.sinks[0]->samples.empty());
        CHECK(heard.sinks[0]->gain == 100);
        CHECK(music.current_track() != 0);
    }
}

TEST_CASE("game sound: a sound that falls to silence already can be stopped, too (#1876)", "[app][audio]") {
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    Heard heard;
    app::GameSound out(&files, heard.system(app::kRemakeVoices), 100, 100);
    REQUIRE(out.play_effect(1, 0));
    out.fade_effect(1);
    REQUIRE(heard.effects().size() == 1);
    CHECK(heard.effects()[0]->samples.size() == kRate / 2);
    out.stop_effects();
    REQUIRE(heard.effects().size() == 1);
    CHECK(heard.effects()[0]->samples.size() == kRate / 100);
    CHECK(heard.effects()[0]->format == audio::PcmFormat{kRate, 1});
    out.stop_effects();
    for (const Heard::Sink* const sink : heard.sinks) {
        CHECK(sink->refused == 0);
    }
}

TEST_CASE("game sound: an effect from the left is louder there, also when it has less hiss (#1979)", "[app][audio]") {
    const std::filesystem::path dir = test::unique_root("openmoo2-game-sound-places");
    std::filesystem::create_directories(dir);
    formats::Bytes wave = sound(400);
    for (std::size_t i = wave.size() - 8820; i < wave.size(); ++i) {
        wave[i] = 192;  // a level of a half
    }
    test::write_galaxy_file(dir / "SOUND.LBX", test::make_lbx(std::vector<formats::Bytes>(42, wave)));
    content::DataFiles files(dir);
    REQUIRE(files.error().empty());
    for (const bool clean : {false, true}) {
        CAPTURE(clean);
        Heard heard;
        app::GameSound out(&files, heard.system(app::kRemakeVoices), 100, 100);
        out.set_features({.clean = clean});
        REQUIRE(out.play_effect_at(24, 0, {.across = -100}));
        const Heard::Sink& sink = *heard.effects().front();
        CHECK(sink.format == audio::PcmFormat{clean ? 48000U : kRate, 2, audio::SampleKind::f32});
        std::array<float, 2> middle{};
        std::memcpy(middle.data(), &sink.samples[sink.samples.size() / 2 / 8 * 8], sizeof(middle));
        const audio::SideGains want = audio::gains_at({.across = -100});
        CHECK(std::abs(middle[0] - 0.5F * want.left) < 0.01F);
        CHECK(std::abs(middle[1] - 0.5F * want.right) < 0.01F);
        CHECK(out.effect_playing(24));
        // It fades and ends like every other one.
        const std::size_t whole = sink.samples.size();
        out.fade_effect(24);
        CHECK(sink.samples.size() <= whole);
        CHECK(sink.samples.size() % 8 == 0);
        std::memcpy(middle.data(), sink.samples.data(), sizeof(middle));
        CHECK(std::abs(middle[0] * want.right - middle[1] * want.left) < 0.001F);  // still from there
        CHECK(middle[0] > 0.1F);
        out.stop_effects();
        CHECK(heard.effects().front()->samples.size() <= sink.format.bytes_per_second() / 100);
    }
    CHECK(default_comfort_settings().sound_places);
    CHECK(effective_comfort_settings({}, false).sound_places);
    CHECK_FALSE(effective_comfort_settings({}, true).sound_places);
}

TEST_CASE("game sound: the library gets one channel and the place, also for a sound that fades (#1878)",
          "[app][audio]") {
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    std::vector<Heard::Placing*> sinks;
    app::GameSound out(&files,
                       {.stream =
                            [&sinks] {
                                auto sink = std::make_unique<Heard::Placing>();
                                sinks.push_back(sink.get());
                                return sink;
                            },
                        .voices = app::kRemakeVoices},
                       100, 40);
    const audio::EffectPlace place{.across = 130, .away = 30};
    const audio::PcmFormat one{kRate + 500, 1, audio::SampleKind::f32};
    REQUIRE(out.play_effect_at(1, 500, place));
    const Heard::Placing& sink = *sinks.at(1);
    CHECK(sink.place == place);
    CHECK(sink.format == one);
    CHECK(sink.samples.size() == std::size_t{kRate} * 10 * sizeof(float));
    CHECK(sink.gain == 40);  // the volumes stay ours
    CHECK(out.effect_playing(1));
    out.fade_effect(1);
    CHECK(sink.place == place);
    CHECK(sink.format == one);
    CHECK(sink.samples.size() == (std::size_t{kRate} + 500) / 2 * sizeof(float));
    out.stop_effects();
    CHECK(sink.place == place);
    CHECK(sink.samples.size() == (std::size_t{kRate} + 500) / 100 * sizeof(float));
    // A sound without a place never asks the library.
    REQUIRE(out.play_effect(2, 0));
    CHECK_FALSE(sinks.at(2)->place);
    CHECK(sinks.at(2)->format == audio::PcmFormat{kRate, 1});
    // A blast says that it is one, also while it fades (#1879).
    const std::uint8_t blast = audio::effect_entry(audio::Effect::blast_8);
    REQUIRE(out.play_effect_at(blast, 0, place));
    CHECK(sinks.at(3)->place == audio::EffectPlace{.across = 130, .away = 30, .blast = true});
    out.fade_effect(blast);
    CHECK(sinks.at(3)->place == audio::EffectPlace{.across = 130, .away = 30, .blast = true});
}

TEST_CASE("game sound: which way to listen the settings mean, and when the library hears of it (#1878)",
          "[app][audio]") {
    ComfortSettings stored;
    CHECK(app::listening_of(effective_comfort_settings(stored, false)) == audio::Listening::by_device);
    CHECK_FALSE(app::rear_music_of(effective_comfort_settings(stored, false)));
    stored.music_rear = true;
    for (const auto& [chosen, how] : {std::pair{Speakers::automatic, audio::Listening::by_device},
                                      {Speakers::stereo, audio::Listening::speakers},
                                      {Speakers::surround_51, audio::Listening::surround_51},
                                      {Speakers::surround_71, audio::Listening::surround_71}}) {
        stored.speakers = chosen;
        CHECK(app::listening_of(effective_comfort_settings(stored, false)) == how);
        CHECK(app::rear_music_of(effective_comfort_settings(stored, false)) == how);
        CHECK_FALSE(app::listening_of(effective_comfort_settings(stored, true)));
        CHECK_FALSE(app::rear_music_of(effective_comfort_settings(stored, true)));
    }
    stored.speakers = Speakers::headphones;
    CHECK(app::listening_of(effective_comfort_settings(stored, false)) == audio::Listening::headphones);
    CHECK_FALSE(app::listening_of(effective_comfort_settings(stored, true)));  // Classic
    stored.sound_places = false;
    CHECK_FALSE(app::listening_of(effective_comfort_settings(stored, false)));

    content::DataFiles files = data();
    Heard heard;
    app::SoundSystem system = heard.system(app::kRemakeVoices);
    std::vector<std::optional<audio::Listening>> said;
    system.listen = [&said](std::optional<audio::Listening> how) { said.push_back(how); };
    app::GameSound out(&files, system, 100, 100);
    out.listen(audio::Listening::headphones);
    out.listen(audio::Listening::headphones);
    out.listen(std::nullopt);
    CHECK(said == std::vector<std::optional<audio::Listening>>{audio::Listening::headphones, std::nullopt});
}

TEST_CASE("game sound: rooms, what has their echo, and Classic that never hears of them (#1880)", "[app][audio]") {
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    struct Echoing final : audio::AudioSink {
        [[nodiscard]] bool open(const audio::PcmFormat&) override { return true; }
        void echo(bool on) override { in_room = on; }
        void queue(std::span<const std::uint8_t>) override {}
        [[nodiscard]] std::size_t queued_bytes() const override { return 1; }  // so the next one gets another sink
        [[nodiscard]] bool is_clock() const noexcept override { return true; }
        void close() override {}
        bool in_room = false;
    };
    ComfortSettings stored;
    CHECK(app::rooms_of(effective_comfort_settings(stored, false)) == 0.0F);
    stored.room_sound = RoomSound::full;
    CHECK(app::rooms_of(effective_comfort_settings(stored, false)) == 1.0F);
    CHECK(app::rooms_of(effective_comfort_settings(stored, true)) == 0.0F);
    using audio::Room;
    using Entered = std::vector<std::pair<Room, float>>;
    for (const bool classic : {false, true}) {
        std::vector<Echoing*> sinks;
        Entered entered;
        app::GameSound out(&files,
                           {.stream =
                                [&sinks] {
                                    auto sink = std::make_unique<Echoing>();
                                    sinks.push_back(sink.get());
                                    return sink;
                                },
                            .voices = app::kRemakeVoices,
                            .room = [&entered](Room room, float strong) { entered.emplace_back(room, strong); }},
                           100, 100);
        audio::GameAudio music(out, 1U);
        const auto last = [&sinks](std::size_t n) { return sinks.at(n)->in_room; };
        app::take_sound_settings(out, music, effective_comfort_settings(stored, classic));
        music.follow_screen("tactical");
        music.effect(audio::Effect::blast_8);  // sink 1
        music.effect(audio::Effect::click);    // sink 2
        music.follow_screen("notice-box");     // a box: the same room
        music.follow_screen("council");
        music.effect(audio::Effect::click);  // sink 3
        music.follow_screen("video");
        music.effect(audio::Effect::blast_8);  // sink 4
        CHECK_FALSE(last(0));                  // the music
        CHECK(last(1) != classic);
        CHECK_FALSE(last(2));
        CHECK(last(3) != classic);
        CHECK_FALSE(last(4));
        CHECK(entered ==
              (classic ? Entered{}
                       : Entered{{Room::none, 1.0F}, {Room::bridge, 1.0F}, {Room::hall, 1.0F}, {Room::none, 1.0F}}));
        // Switched off and on while a room is open.
        music.follow_screen("ground-combat");
        entered.clear();
        ComfortSettings off = stored;
        off.room_sound = RoomSound::off;
        app::take_sound_settings(out, music, effective_comfort_settings(off, classic));
        music.effect(audio::Effect::blast_8);  // sink 5
        CHECK_FALSE(last(5));
        app::take_sound_settings(out, music, effective_comfort_settings(stored, classic));
        music.effect(audio::Effect::blast_8);  // sink 6
        CHECK(last(6) != classic);
        CHECK(entered.empty() == classic);
        CHECK((classic || entered.back() == std::pair{Room::planet, 1.0F}));
    }
}

TEST_CASE("game sound: Classic never loads the sound library, the Remake does (#1878)", "[app][audio]") {
    const test::SilentDevice device;  // the real ways to a device, on the driver that plays nothing
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    ComfortSettings stored;
    stored.speakers = Speakers::headphones;
    const int before = platform::spatial_libraries_loaded();
    for (const bool silent : {false, true}) {
        const app::SoundSystem classic = app::sound_of_player(silent, true);
        CHECK_FALSE(classic.listen);
        CHECK_FALSE(classic.music);
        CHECK_FALSE(classic.music_to_rear);
        CHECK_FALSE(classic.look_at_speakers);
        CHECK_FALSE(classic.room);
        CHECK_FALSE(classic.has_rooms);
        app::GameSound out(&files, classic, 100, 100);
        audio::GameAudio music(out, 1U);
        app::take_sound_settings(out, music, effective_comfort_settings(stored, true));
        music.order({.effect = audio::Effect::beam_2, .place = audio::EffectPlace{.across = -90}});
        CHECK(out.play_effect_at(1, 0, {.across = -90}));
    }
    CHECK_FALSE(app::sound_of_player(true, false).listen);  // nor does a run without sound
    CHECK(platform::spatial_libraries_loaded() == before);
    if (!std::filesystem::exists(platform::spatial_library_file(content::executable_dir()))) {
        SKIP("the library is not beside this program");
    }
    app::GameSound out(&files, app::sound_of_player(false, false), 100, 100);
    audio::GameAudio music(out, 1U);
    app::take_sound_settings(out, music, effective_comfort_settings(stored, false));
    CHECK(platform::spatial_libraries_loaded() >= 1);
    REQUIRE(out.play_effect_at(kSeconds, 0, {.across = -90}));
    CHECK(out.effect_playing(kSeconds));
    CHECK(test::wait_until([&out] {
        out.tick();
        return !out.effect_playing(kSeconds);
    }));
}

TEST_CASE("game sound: in the Remake a lower volume is heard while the music goes down (#2167)",
          "[app][audio][classic]") {
    using namespace std::chrono_literals;
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    for (const std::size_t voices : {app::kRemakeVoices, app::kClassicVoices}) {
        CAPTURE(voices);
        Heard heard;
        app::GameSound out(&files, heard.system(voices), 100, 100);
        REQUIRE(out.start_music(1, true));
        out.pass(2s);
        REQUIRE(out.start_music(8, true));
        out.set_volumes(10, 100);
        // Classic keeps the way it had: the old piece goes on down from where it was.
        CHECK(heard.sinks[0]->gain == (voices == app::kRemakeVoices ? 10 : 100));
        out.pass(2s);
        out.pass(2s);
        CHECK(heard.sinks[0]->gain == 10);
        CHECK(out.music_playing());
    }
}

TEST_CASE("game sound: without music the way to silence in the background goes by the time, too (#2169)",
          "[app][audio]") {
    using namespace std::chrono_literals;
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    for (const bool film_only : {true, false}) {
        CAPTURE(film_only);
        Heard heard;
        app::SoundSystem system = heard.system(app::kRemakeVoices);
        std::chrono::steady_clock::time_point now{1h};
        system.now = [&now] { return now; };
        app::GameSound out(&files, system, audio::Volumes{.music = 0, .effects = 60, .clicks = 60, .films = 40});
        Heard::Sink film;
        out.watch_film(&film);
        if (film_only) {
            REQUIRE(film.open({kRate, 1}));
        } else {
            REQUIRE(out.play_effect(1, 0));
        }
        const auto gain = [&] { return film_only ? film.gain : heard.effects()[0]->gain; };
        const int full = gain();
        out.tick();
        out.set_away(true);
        for (int n = 0; n < 100; ++n) {  // many pictures in no time at all
            out.tick();
        }
        CHECK(gain() == full);
        now += 250ms;
        out.tick();
        CHECK(gain() == 0);
    }
}
