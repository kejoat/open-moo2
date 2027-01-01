// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The game's random number generator (docs/re/rng.md): one 32-bit LCG state for the whole simulation. Pure integer
// code with explicit wrapping, no I/O and no clock (ADR 0005). Classic mode must reproduce the original's stream
// bit for bit, so the algorithm and the draw order are fixed.
#include <cstdint>
#include <vector>

namespace openmoo2::sim {

// Unsigned wrapping helpers: the arithmetic is mod 2^32 by definition, written out so no reader has to wonder about
// overflow (unsigned wrap is well defined in C++, these only name the intent).
[[nodiscard]] constexpr std::uint32_t wrap_mul(std::uint32_t a, std::uint32_t b) noexcept {
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(a) * b);  // low 32 bits of the product
}
[[nodiscard]] constexpr std::uint32_t wrap_add(std::uint32_t a, std::uint32_t b) noexcept {
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(a) + b);
}

// One LCG step: S' = S * 0x41C64E6D + 0x3039 (mod 2^32).
[[nodiscard]] constexpr std::uint32_t rng_step(std::uint32_t state) noexcept {
    return wrap_add(wrap_mul(state, 0x41C64E6DU), 0x3039U);
}

// One logged draw: the n of rnd(n) and the generator state after the draw (rejected steps included). The turn loop uses
// the log to compare the draws of every step with the original's recorded turns (docs/re/turn-sequence.md).
struct Draw {
    std::uint32_t n = 0;
    std::uint32_t state = 0;
    friend bool operator==(const Draw&, const Draw&) = default;
};

// A number of its own for every draw (Rng::set_draws): then no draw follows from another one. Only the making of a game
// for people at several computers takes them (#2595); everything else goes on from one state, as the original does.
// `sim` has no random source itself: the numbers come from the caller, who keeps the object alive.
class DrawSource {
public:
    DrawSource() = default;
    DrawSource(const DrawSource&) = delete;
    DrawSource& operator=(const DrawSource&) = delete;
    virtual ~DrawSource() = default;
    // Any 32 bits, each as likely.
    [[nodiscard]] virtual std::uint32_t next() noexcept = 0;
    // It had to give others: nobody may play what was made with it.
    [[nodiscard]] virtual bool failed() const noexcept { return false; }
};

// The original's random generator; one state per game.
class Rng {
public:
    // Seeded with 0 or a given state.
    constexpr Rng() noexcept = default;
    explicit constexpr Rng(std::uint32_t seed) noexcept : state_(seed) {}

    // srand: the state is simply set (also used to restore a state saved with seed()).
    constexpr void set_seed(std::uint32_t seed) noexcept { state_ = seed; }
    // The current state, which is also the seed that reproduces everything drawn from here on.
    [[nodiscard]] constexpr std::uint32_t seed() const noexcept { return state_; }

    // Advance by one step and return the new state. Counts as one draw step for the parity counter.
    constexpr std::uint32_t next_raw() noexcept {
        state_ = rng_step(state_);
        ++steps_;
        return state_;
    }

    // Integer in 1..n. n == 0 gives 1 and leaves the state alone: our own safe choice, NOT the original's behaviour
    // (the original divides by n first and faults with a divide error; routine oracle #46, docs/re/rng.md), so a
    // parity run must never reach it. Otherwise rejection sampling on
    // the whole 32-bit state: steps again while the state is in the biased tail >= (0xFFFFFFFF / n) * n, then the
    // result is state / (0xFFFFFFFF / n) + 1. A division (high bits decide), not a modulo: the weak low bits of the
    // LCG never show. With a source of draws the state is a new one first; a rejected one still goes on by steps.
    constexpr std::uint32_t rnd(std::uint32_t n) noexcept {
        if (n == 0U) {
            return 1U;
        }
        ++calls_;
        if (draws_ != nullptr) {
            state_ = draws_->next();
        }
        const std::uint32_t q = 0xFFFFFFFFU / n;
        const std::uint32_t limit = wrap_mul(q, n);  // q * n <= 0xFFFFFFFF, never wraps
        for (;;) {
            const std::uint32_t s = next_raw();
            if (s < limit) {
                if (log_ != nullptr) {
                    log_->push_back({n, s});
                }
                return s / q + 1U;
            }
        }
    }

    // 0..n-1 convenience (rnd(n) - 1); not a separate routine in the original. n == 0 gives 0.
    constexpr std::uint32_t rnd0(std::uint32_t n) noexcept { return rnd(n) - 1U; }

    // Draw counters for parity runs (ADR 0005): rnd() calls that drew (n > 0) and LCG steps taken (>= calls, the
    // difference is rejections). They never affect the stream and are not part of the saved state.
    [[nodiscard]] constexpr std::uint64_t calls() const noexcept { return calls_; }
    [[nodiscard]] constexpr std::uint64_t steps() const noexcept { return steps_; }
    constexpr void reset_counters() noexcept {
        calls_ = 0;
        steps_ = 0;
    }

    // Logs every following draw into `log` (nullptr = stop); the log never affects the stream. Copies of the generator
    // share the pointer, so a turn loop that lends it to a port state still gets one log.
    constexpr void set_log(std::vector<Draw>* log) noexcept { log_ = log; }

    // Takes the state of every following draw from `draws` (nullptr = one stream, as the original). Copies of the
    // generator share it, as with the log.
    constexpr void set_draws(DrawSource* draws) noexcept { draws_ = draws; }

    // Galaxy seed of a new game (docs/re/rng.md): the original stores the then-current state as the galaxy seed and
    // reseeds with it, so the galaxy can be rebuilt from this one number. Returns the stored seed.
    constexpr std::uint32_t begin_galaxy() noexcept {
        const std::uint32_t galaxy_seed = state_;
        state_ = galaxy_seed;
        return galaxy_seed;
    }
    // Rebuilding a known galaxy: reseed with the stored galaxy seed.
    constexpr void restore_galaxy(std::uint32_t galaxy_seed) noexcept { state_ = galaxy_seed; }

private:
    std::uint32_t state_ = 0;
    std::uint64_t calls_ = 0;
    std::uint64_t steps_ = 0;
    std::vector<Draw>* log_ = nullptr;
    DrawSource* draws_ = nullptr;
};

}  // namespace openmoo2::sim
