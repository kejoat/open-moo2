// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How long this program has worked, for tests that something is not done far too often (#2435): the time in which other
// programs had the processor does not count, so a busy machine makes no test red. With all its threads: a script of a
// campaign runs on one of its own.
namespace openmoo2::test {

// Seconds of the processor that this program has had so far. A wait costs none.
[[nodiscard]] double worked_seconds();

// Those that `work` takes.
template <class Work>
[[nodiscard]] double worked_seconds_of(Work&& work) {
    const double before = worked_seconds();
    work();
    return worked_seconds() - before;
}

}  // namespace openmoo2::test
