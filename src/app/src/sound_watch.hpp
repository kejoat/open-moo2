// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// When the connection to the sound server is to be begun anew (#1579): the queues stand still, or a device has gone.
// Only the decision; app/src/game_sound.cpp looks at the queues and does it.
#include <chrono>

namespace openmoo2::app {

class SoundWatch {
public:
    using Clock = std::chrono::steady_clock;

    SoundWatch();

    // Once per screen tick. `waits`: sound lies in a queue; `moves`: some of it was played since the last look. True:
    // begin the connection anew, now. Only time in which the program ran counts, so a computer that slept, a program
    // that was stopped and a slow one are no reason.
    [[nodiscard]] bool look(Clock::time_point now, bool waits, bool moves);
    // A device was pulled out, or its server has ended: SDL plays into nothing from now on, and the queues move.
    void device_gone();
    // What came of the new connection. Without an answer the next try follows by itself.
    void connected();
    // `no_device`: nothing was ever lost, there was only no device yet; then the tries stay close together.
    void no_answer(bool no_device = false);

private:
    Clock::time_point last_{};
    Clock::duration stands_{};      // so long nothing has moved
    Clock::duration patience_;      // so long it may; more after every new connection that did not help
    Clock::duration until_next_{};  // a new connection after this time; 0 = none is planned
    Clock::duration pause_;         // before the next try without an answer
};

}  // namespace openmoo2::app
