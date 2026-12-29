// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// For tests that need a real stream of the sound library: its silent driver, which takes the samples at the speed of a
// sound card and plays them nowhere. A test that does not get this driver stops before it opens a device.
#include <SDL3/SDL.h>

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <string>
#include <thread>

namespace openmoo2::test {

// Holds the sound library on its silent driver while it lives.
class SilentDevice {
public:
    SilentDevice() {
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
        started_ = SDL_InitSubSystem(SDL_INIT_AUDIO);
        const char* driver = started_ ? SDL_GetCurrentAudioDriver() : nullptr;
        INFO("driver: " << (driver != nullptr ? driver : SDL_GetError()));
        const bool silent = driver != nullptr && std::string{driver} == "dummy";
        if (!silent && started_) {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        }
        REQUIRE(silent);
    }
    ~SilentDevice() { SDL_QuitSubSystem(SDL_INIT_AUDIO); }
    SilentDevice(const SilentDevice&) = delete;
    SilentDevice& operator=(const SilentDevice&) = delete;

private:
    bool started_ = false;
};

// Asks every few milliseconds until `done` says yes; false after a minute: the sounds of the tests are short, but on a
// busy machine the device takes them slowly (#2435).
template <class Done>
[[nodiscard]] bool wait_until(Done done) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (!done()) {
        if (std::chrono::steady_clock::now() > end) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
}

}  // namespace openmoo2::test
