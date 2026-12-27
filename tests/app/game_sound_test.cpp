// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game's music and effects on the sound library's silent driver, with made-up sounds: what waits for the end of a
// sound gets it (#1646). Nothing is heard, no game data.
#include "../../src/app/src/game_sound.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "../formats/lbx_builder.hpp"
#include "../formats/text_builder.hpp"
#include "../platform/silent_device.hpp"
#include "../test_tmp.hpp"
#include "../ui/galaxy_fixture.hpp"
#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/content/data_files.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint32_t kRate = 22050;  // that of nearly every sound of the game

// Silence that lasts so many milliseconds.
formats::Bytes sound(std::uint32_t millis) {
    return test::make_wav(1, kRate, 8, std::size_t{kRate} * millis / 1000);
}

// A data folder with made-up music and effects: entry 1 of the effects lasts, all others are short.
content::DataFiles data() {
    const std::filesystem::path dir = test::unique_root("openmoo2-game-sound");
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    test::write_galaxy_file(dir / "STREAM.LBX", test::make_lbx(std::vector<formats::Bytes>(11, sound(3000))));
    test::write_galaxy_file(dir / "STREAMHD.LBX", test::make_lbx(std::vector<formats::Bytes>(21, sound(100))));
    std::vector<formats::Bytes> effects(42, sound(150));
    effects[1] = sound(10000);
    test::write_galaxy_file(dir / "SOUND.LBX", test::make_lbx(effects));
    return content::DataFiles(dir);
}

}  // namespace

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

TEST_CASE("game sound: an effect takes a channel that is free, not one that still sounds", "[app][audio]") {
    const test::SilentDevice device;
    content::DataFiles files = data();
    REQUIRE(files.error().empty());
    app::GameSound out(&files, false, 100, 100);
    REQUIRE(out.play_effect(1, 0));
    // As many short ones as there are channels, each after the one before.
    for (std::uint8_t k = 0; k < app::GameSound::kEffectChannels; ++k) {
        const auto entry = static_cast<std::uint8_t>(10 + k);
        REQUIRE(out.play_effect(entry, 0));
        CHECK(out.effect_playing(entry));
        CHECK(test::wait_until([&] { return !out.effect_playing(entry); }));
    }
    CHECK(out.effect_playing(1));
    out.stop_effects();
    CHECK_FALSE(out.effect_playing(1));
}
