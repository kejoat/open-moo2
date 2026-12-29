// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The stream of sound of the platform with the sound library's silent driver: nothing is heard. When has a sound
// ended (#1646)?
#include "openmoo2/platform/audio_stream.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

#include "silent_device.hpp"

using namespace openmoo2;

TEST_CASE("audio stream: a sound that has been played to its end is no longer queued", "[platform][audio]") {
    const test::SilentDevice device;
    // The device runs with 44,100 Hz or more: the game's sounds, nearly all of 22,050 Hz or less, are converted.
    for (const audio::PcmFormat format :
         {audio::PcmFormat{22050, 1}, audio::PcmFormat{22050, 2}, audio::PcmFormat{11025, 2}, audio::PcmFormat{8000, 1},
          audio::PcmFormat{44100, 1}}) {
        for (const int percent : {100, 0}) {  // also when the player hears nothing of it
            if (percent == 0 && format.rate != 22050) {
                continue;
            }
            CAPTURE(format.rate, format.channels, percent);
            platform::AudioStream stream;
            REQUIRE(stream.open(format));
            CHECK(stream.set_gain(percent));
            CHECK(stream.queued_bytes() == 0);
            const std::vector<std::uint8_t> sound(std::size_t{format.rate} / 5 * format.channels, 128);
            stream.queue(sound);
            CHECK(stream.queued_bytes() > 0);
            CHECK(test::wait_until([&] { return stream.queued_bytes() == 0; }));
            // More may come after a pause, as in a film: it is played as well.
            stream.queue(sound);
            CHECK(stream.queued_bytes() > 0);
            CHECK(test::wait_until([&] { return stream.queued_bytes() == 0; }));
        }
    }
}

TEST_CASE("audio stream: a queue that is filled up in time never counts as ended", "[platform][audio]") {
    const test::SilentDevice device;
    platform::AudioStream stream;
    const audio::PcmFormat format{22050, 1};
    REQUIRE(stream.open(format));
    const std::vector<std::uint8_t> piece(format.bytes_per_second() / 4, 128);
    // As the looping music does it, in quarters of a second; ten seconds ahead and not one, for on a busy machine the
    // test itself can stand still for a while (#2435).
    std::size_t given = 0;
    int empty = 0;
    const auto fill = [&] {
        while (stream.queued_bytes() < 10 * format.bytes_per_second()) {
            stream.queue(piece);
            given += piece.size();
        }
    };
    fill();
    const std::size_t at_first = given;
    CHECK(test::wait_until([&] {
        empty += stream.queued_bytes() == 0 ? 1 : 0;
        fill();
        return given >= at_first + 4 * piece.size();
    }));
    CHECK(empty == 0);
}
