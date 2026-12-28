// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Numbers, texts and lists as bytes, and back (docs/design/network-messages.md section 3). `WireWriter` and
// `WireReader` have the same functions, so one function template describes a message for both directions and the two
// cannot drift apart:
//
//   template <class Wire>
//   void fields(Wire& w, net::Ref<Wire, Seat> seat) {
//       w.whole(seat.empire, 0, 12, "empire");
//       w.words(seat.name, 20, "name");
//   }
//
// The bytes come from strangers. The reader checks every length and number against the limit of its place and against
// the bytes that are there before it takes memory; the first fault is kept with its place, and from then on everything
// reads as nothing. What it takes, the writer writes byte for byte the same. Numbers are little-endian.
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace openmoo2::net {

using Bytes = std::vector<std::uint8_t>;

// Which signs a text may have.
enum class Signs : std::uint8_t {
    printed,  // no control characters; letters above 0x7E in any encoding
    line,     // everything but the end of a line and of a text (a line of a save)
};
[[nodiscard]] bool signs_allowed(std::string_view text, Signs signs) noexcept;

// What the writer only reads and the reader fills.
template <class Wire, class T>
using Ref = std::conditional_t<Wire::kWrites, const T&, T&>;

// How many bytes a number of type T takes: those of its type. A `bool` is no number here.
template <class T>
concept WireWhole = std::integral<T> && !std::same_as<T, bool> && sizeof(T) <= 4;

class WireWriter {
public:
    static constexpr bool kWrites = true;

    // A number from `least` to `most`; another one is a fault of the program that sends, and nothing is sent.
    template <WireWhole T>
    void whole(const T& value, std::int64_t least, std::int64_t most, std::string_view what) {
        if (std::int64_t{value} < least || std::int64_t{value} > most) {
            fail(std::format("{} is {}, allowed is {} to {}", what, std::int64_t{value}, least, most));
            return;
        }
        put(static_cast<std::uint32_t>(value), sizeof(T));
    }
    template <WireWhole T>
    void whole(const T& value, std::string_view what) {
        whole(value, std::numeric_limits<T>::min(), std::numeric_limits<T>::max(), what);
    }
    void flag(bool value, std::string_view /*what*/) { put(value ? 1U : 0U, 1); }
    // An enumeration with the values 0 to `last`.
    template <class E>
        requires std::is_enum_v<E>
    void choice(const E& value, E last, std::string_view what) {
        const auto n = static_cast<std::uint8_t>(value);
        whole(n, 0, static_cast<std::uint8_t>(last), what);
    }
    // A text that has to arrive as it is: too long or with another sign it is a fault.
    void exact(const std::string& text, std::size_t most, Signs signs, std::string_view what);
    // A text for a person to read: cut where it is too long, a control character becomes a question mark. `mark`: a
    // control character that may stand in front (a note for the program, with the text behind it).
    void words(const std::string& text, std::size_t most, std::string_view what, char mark = 0);
    void bytes(std::span<const std::uint8_t> data, std::size_t most, std::string_view what);
    // Exactly as many bytes as the array has, without a length.
    template <std::size_t N>
    void block(const std::array<std::uint8_t, N>& data, std::string_view /*what*/) {
        out_.insert(out_.end(), data.begin(), data.end());
    }
    template <class List, class Each>
    void list(const List& items, std::size_t most, std::string_view what, Each each) {
        if (items.size() > most) {
            fail(std::format("{}: {} entries, at most {}", what, items.size(), most));
            return;
        }
        put(static_cast<std::uint32_t>(items.size()), 4);
        for (const auto& item : items) {
            each(*this, item);
        }
    }
    template <class T, class Each>
    void maybe(const std::optional<T>& value, std::string_view what, Each each) {
        flag(value.has_value(), what);
        if (value) {
            each(*this, *value);
        }
    }

    [[nodiscard]] bool ok() const noexcept { return fault_.empty(); }
    [[nodiscard]] const std::string& fault() const noexcept { return fault_; }
    void fail(std::string why);
    [[nodiscard]] Bytes take() { return std::move(out_); }

private:
    void put(std::uint32_t value, std::size_t size);
    Bytes out_{};
    std::string fault_{};
};

class WireReader {
public:
    static constexpr bool kWrites = false;

    explicit WireReader(std::span<const std::uint8_t> data) noexcept : data_(data) {}

    template <WireWhole T>
    void whole(T& value, std::int64_t least, std::int64_t most, std::string_view what) {
        // Read with the sign of its type.
        const std::uint32_t raw = get(sizeof(T), what);
        const std::int64_t n = std::int64_t{static_cast<T>(raw)};
        if (ok() && (n < least || n > most)) {
            fail(std::format("{} is {}, allowed is {} to {}", what, n, least, most));
        }
        value = ok() ? static_cast<T>(raw) : T{};
    }
    template <WireWhole T>
    void whole(T& value, std::string_view what) {
        whole(value, std::numeric_limits<T>::min(), std::numeric_limits<T>::max(), what);
    }
    void flag(bool& value, std::string_view what) {
        std::uint8_t n = 0;
        whole(n, 0, 1, what);
        value = n == 1;
    }
    template <class E>
        requires std::is_enum_v<E>
    void choice(E& value, E last, std::string_view what) {
        std::uint8_t n = 0;
        whole(n, 0, static_cast<std::uint8_t>(last), what);
        value = static_cast<E>(n);
    }
    void exact(std::string& text, std::size_t most, Signs signs, std::string_view what);
    void words(std::string& text, std::size_t most, std::string_view what, char mark = 0);
    void bytes(Bytes& data, std::size_t most, std::string_view what);
    template <std::size_t N>
    void block(std::array<std::uint8_t, N>& data, std::string_view what) {
        const auto from = take(N, what);
        for (std::size_t n = 0; n < N; ++n) {
            data[n] = n < from.size() ? from[n] : std::uint8_t{0};
        }
    }
    // The memory grows with the entries that are there, never with the number that is claimed.
    template <class List, class Each>
    void list(List& items, std::size_t most, std::string_view what, Each each) {
        const std::size_t count = size_of(most, what);
        items.clear();
        for (std::size_t n = 0; n < count && ok(); ++n) {
            each(*this, items.emplace_back());
        }
        if (!ok()) {
            items.clear();
        }
    }
    template <class T, class Each>
    void maybe(std::optional<T>& value, std::string_view what, Each each) {
        bool there = false;
        flag(there, what);
        value.reset();
        if (there) {
            each(*this, value.emplace());
        }
    }

    [[nodiscard]] bool ok() const noexcept { return fault_.empty(); }
    // "seat: empire is 200, allowed is 0 to 12 (byte 0)"; only our own words and numbers, nothing of the sender's.
    [[nodiscard]] const std::string& fault() const noexcept { return fault_; }
    void fail(std::string why);
    // Everything was read: bytes behind the end are a fault, too.
    void end();
    [[nodiscard]] std::size_t left() const noexcept { return data_.size() - at_; }

private:
    [[nodiscard]] std::uint32_t get(std::size_t size, std::string_view what);
    [[nodiscard]] std::span<const std::uint8_t> take(std::size_t size, std::string_view what);
    // A length: at most `most`, and at most as many as bytes are left.
    [[nodiscard]] std::size_t size_of(std::size_t most, std::string_view what);
    std::span<const std::uint8_t> data_;
    std::size_t at_ = 0;
    std::string fault_{};
};

}  // namespace openmoo2::net
