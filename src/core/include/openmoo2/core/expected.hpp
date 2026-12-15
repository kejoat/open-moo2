// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Minimal value-or-error result type (the subset of C++23 std::expected that the code needs, usable with C++20 on
// MSVC and GCC 13). Parsers return Expected<T, Error> instead of throwing: bad input is an expected case.
//
//   Expected<int, std::string> parse(...);
//   auto r = parse(...);
//   if (!r) { log(r.error()); return; }
//   use(*r);
#include <cstdlib>
#include <utility>
#include <variant>

namespace openmoo2 {

template <class E>
struct Unexpected {
    E error;
};
template <class E>
Unexpected(E) -> Unexpected<E>;

template <class T, class E>
class [[nodiscard]] Expected {
public:
    Expected(T value) : v_(std::in_place_index<0>, std::move(value)) {}  // NOLINT(google-explicit-constructor)
    Expected(Unexpected<E> e)
        : v_(std::in_place_index<1>, std::move(e.error)) {}  // NOLINT(google-explicit-constructor)

    [[nodiscard]] bool has_value() const noexcept { return v_.index() == 0; }
    explicit operator bool() const noexcept { return has_value(); }

    // Accessing the wrong alternative is a bug in the caller: terminate instead of undefined behaviour.
    [[nodiscard]] T& value() & {
        check(true);
        return *std::get_if<0>(&v_);
    }
    [[nodiscard]] const T& value() const& {
        check(true);
        return *std::get_if<0>(&v_);
    }
    [[nodiscard]] T&& value() && {
        check(true);
        return std::move(*std::get_if<0>(&v_));
    }
    [[nodiscard]] const E& error() const& {
        check(false);
        return *std::get_if<1>(&v_);
    }
    [[nodiscard]] T& operator*() & { return value(); }
    [[nodiscard]] const T& operator*() const& { return value(); }
    [[nodiscard]] T&& operator*() && { return std::move(*this).value(); }
    [[nodiscard]] T* operator->() { return &value(); }
    [[nodiscard]] const T* operator->() const { return &value(); }

private:
    void check(bool want_value) const noexcept {
        if (has_value() != want_value) {
            std::abort();
        }
    }
    std::variant<T, E> v_;
};

}  // namespace openmoo2
