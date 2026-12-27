// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The connection that all streams share (#1579), with SDL's dummy driver: nothing is heard.
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <thread>
#include <vector>

#include "openmoo2/platform/audio_stream.hpp"
#include "openmoo2/platform/sound_trial.hpp"
#include "silent_device.hpp"

using namespace openmoo2;

TEST_CASE("sound connection: it ends for all streams at once and comes back with the next one", "[platform][audio]") {
    {
        const test::SilentDevice device;  // stops the test when there is another driver
    }
    const audio::PcmFormat format{22050, 1};
    platform::AudioStream music;
    platform::AudioStream effect;
    platform::AudioStream film;  // was open once and still holds the connection
    REQUIRE(film.open(format));
    film.close();
    REQUIRE(music.open(format));
    REQUIRE(effect.open(format));
    platform::drop_sound_connection();
    CHECK_FALSE(music.is_clock());
    CHECK_FALSE(effect.is_clock());
    platform::drop_sound_connection();  // nothing left to end
    REQUIRE(music.open(format));
    // It plays: the queue gets less.
    music.queue(std::vector<std::uint8_t>(22050, 0x80));
    const std::size_t full = music.queued_bytes();
    CHECK(full > 0);
    for (int i = 0; i < 200 && music.queued_bytes() >= full; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    CHECK(music.queued_bytes() < full);
}

TEST_CASE("sound trial: this kind of server opens a device", "[platform][audio]") {
    const test::SilentDevice device;
    CHECK(platform::sound_check("dummy") == 0);
}

#if !defined(_WIN32)
TEST_CASE("sound trial: a process that hangs is ended, and nobody waits for it (#1579)", "[platform][audio]") {
    using platform::SoundAnswer;
    using Clock = std::chrono::steady_clock;
    const auto answer = [](platform::SoundTrial& trial) {
        SoundAnswer last = SoundAnswer::waiting;
        CHECK(test::wait_until([&] {
            const auto before = Clock::now();
            last = trial.look();
            CHECK(Clock::now() - before < std::chrono::seconds{1});
            return last != SoundAnswer::waiting;
        }));
        return last;
    };
    platform::SoundTrial good({"/bin/sh", "-c", "exit 0"}, std::chrono::seconds{4});
    CHECK(answer(good) == SoundAnswer::yes);
    CHECK(answer(good) == SoundAnswer::yes);  // once more
    platform::SoundTrial bad({"/bin/sh", "-c", "exit 1"}, std::chrono::seconds{4});
    CHECK(answer(bad) == SoundAnswer::no);
    platform::SoundTrial hangs({"/bin/sleep", "60"}, std::chrono::milliseconds{200});
    CHECK(answer(hangs) == SoundAnswer::no);
    platform::SoundTrial missing({"/no/such/program"}, std::chrono::seconds{4});
    CHECK(answer(missing) == SoundAnswer::no);
    const auto before = Clock::now();
    {
        platform::SoundTrial left({"/bin/sleep", "60"}, std::chrono::seconds{60});
        CHECK(left.look() == SoundAnswer::waiting);
    }
    CHECK(Clock::now() - before < std::chrono::seconds{4});
}
#endif
