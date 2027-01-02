// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reading a whole file (read_file.hpp).
#include "openmoo2/core/read_file.hpp"

#include <algorithm>
#include <atomic>
#include <format>
#include <fstream>
#include <system_error>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/core/safe_file.hpp"

namespace openmoo2 {
namespace {

// Whom a test asks whether another program holds a file (HeldAtReading); null = nobody.
std::atomic<const std::function<bool(const std::filesystem::path&)>*> held_at_reading{nullptr};
bool held_by_test(const std::filesystem::path& file) {
    const auto* const held = held_at_reading.load();
    return held != nullptr && (*held)(file);
}

// Fills `out` with the first bytes of a file; how many there were.
template <class Bytes>
std::size_t read_into(const std::filesystem::path& file, Bytes& out) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return 0;
    }
    in.read(reinterpret_cast<char*>(out.data()),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
            static_cast<std::streamsize>(out.size()));
    return static_cast<std::size_t>(in.gcount());
}

template <class Bytes>
Expected<Bytes, ReadError> read_whole(const std::filesystem::path& file, std::uint64_t most) {
    using Why = ReadError::Why;
    std::error_code ec;
    const std::filesystem::file_status what = std::filesystem::status(file, ec);
    if (!std::filesystem::is_regular_file(what)) {
        const bool missing = what.type() == std::filesystem::file_type::not_found;
        return Unexpected{ReadError{.why = missing ? Why::missing : ec ? Why::unreadable : Why::no_file}};
    }
    const std::uint64_t size = std::filesystem::file_size(file, ec);
    if (ec || held_by_test(file)) {
        return Unexpected{ReadError{.why = Why::unreadable}};
    }
    if (size > most) {
        OPENMOO2_LOG_DEBUG("core", "'{}' is not read: {} bytes, at most {}", log::path_str(file), size, most);
        return Unexpected{ReadError{.why = Why::too_large, .size = size, .most = most}};
    }
    Bytes out(static_cast<std::size_t>(size), typename Bytes::value_type{});
    if (size != 0 && read_into(file, out) != out.size()) {
        return Unexpected{ReadError{.why = Why::unreadable, .size = size}};
    }
    if (size == 0 && !std::ifstream{file, std::ios::binary}) {
        return Unexpected{ReadError{.why = Why::unreadable}};
    }
    return out;
}

// The same with patience for a file another program holds.
template <class Bytes>
Expected<Bytes, ReadError> read_patiently(const std::filesystem::path& file, std::uint64_t most, Patience& patience) {
    const auto start = std::chrono::steady_clock::now();
    const auto waited = [&start] {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
    };
    auto read = read_whole<Bytes>(file, most);
    while (!read && read.error().why == ReadError::Why::unreadable && patience.wait()) {
        read = read_whole<Bytes>(file, most);
        if (read) {
            OPENMOO2_LOG_INFO("core", "'{}' could be read after {} ms", log::path_str(file), waited().count());
        }
    }
    return read;
}

}  // namespace

bool Patience::wait() {
    constexpr std::chrono::seconds kNextLook{5};
    if (all_ <= std::chrono::milliseconds::zero()) {
        return false;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - last_ > kNextLook) {
        until_ = now + all_;
    }
    last_ = now;
    return wait_for_next_try(until_);
}

std::string ReadError::text() const {
    switch (why) {
        case Why::missing:
            return "there is no such file";
        case Why::no_file:
            return "it is no ordinary file";
        case Why::too_large:
            return std::format("it has {} bytes, at most {} are read", size, most);
        case Why::unreadable:
            break;
    }
    return "the file cannot be read";
}

std::string ReadError::text_de() const {
    switch (why) {
        case Why::missing:
            return "es gibt diese Datei nicht";
        case Why::no_file:
            return "das ist keine gewöhnliche Datei";
        case Why::too_large:
            return std::format("sie hat {} Bytes, gelesen werden höchstens {}", size, most);
        case Why::unreadable:
            break;
    }
    return "die Datei lässt sich gerade nicht lesen";
}

Expected<std::vector<std::uint8_t>, ReadError> read_file_bytes(const std::filesystem::path& file, std::uint64_t most,
                                                               std::chrono::milliseconds patience) {
    Patience one{patience};
    return read_patiently<std::vector<std::uint8_t>>(file, most, one);
}
Expected<std::vector<std::uint8_t>, ReadError> read_file_bytes(const std::filesystem::path& file, std::uint64_t most,
                                                               Patience& patience) {
    return read_patiently<std::vector<std::uint8_t>>(file, most, patience);
}

Expected<std::string, ReadError> read_file_text(const std::filesystem::path& file, std::uint64_t most,
                                                std::chrono::milliseconds patience) {
    Patience one{patience};
    return read_patiently<std::string>(file, most, one);
}
Expected<std::string, ReadError> read_file_text(const std::filesystem::path& file, std::uint64_t most,
                                                Patience& patience) {
    return read_patiently<std::string>(file, most, patience);
}

std::vector<std::uint8_t> first_file_bytes(const std::filesystem::path& file, std::size_t count) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec) || held_by_test(file)) {
        return {};
    }
    std::vector<std::uint8_t> out(count);
    out.resize(read_into(file, out));
    return out;
}

HeldAtReading::HeldAtReading(std::function<bool(const std::filesystem::path&)> held) : held_(std::move(held)) {
    held_at_reading.store(&held_);
}
HeldAtReading::~HeldAtReading() {
    held_at_reading.store(nullptr);
}

}  // namespace openmoo2
