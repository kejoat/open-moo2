// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The checked writer and reader of a message (wire.hpp).
#include "openmoo2/net/wire.hpp"

#include <algorithm>

namespace openmoo2::net {
namespace {

bool control(char c) noexcept {
    const auto n = static_cast<unsigned char>(c);
    return n < 0x20 || n == 0x7F;
}

}  // namespace

bool signs_allowed(std::string_view text, Signs signs) noexcept {
    return std::ranges::none_of(
        text, [signs](char c) { return signs == Signs::printed ? control(c) : c == '\0' || c == '\n' || c == '\r'; });
}

// ---- writing ----

void WireWriter::fail(std::string why) {
    if (fault_.empty()) {
        fault_ = std::move(why);
    }
}

void WireWriter::put(std::uint32_t value, std::size_t size) {
    for (std::size_t n = 0; n < size; ++n) {
        out_.push_back(static_cast<std::uint8_t>(value >> (8U * n)));
    }
}

void WireWriter::bytes(std::span<const std::uint8_t> data, std::size_t most, std::string_view what) {
    if (data.size() > most) {
        fail(std::format("{} has {} bytes, at most {}", what, data.size(), most));
        return;
    }
    put(static_cast<std::uint32_t>(data.size()), 4);
    out_.insert(out_.end(), data.begin(), data.end());
}

void WireWriter::exact(const std::string& text, std::size_t most, Signs signs, std::string_view what) {
    if (text.size() > most || !signs_allowed(text, signs)) {
        fail(std::format("{}: {} letters, at most {}, or a sign that no such text has", what, text.size(), most));
        return;
    }
    put(static_cast<std::uint32_t>(text.size()), 4);
    out_.insert(out_.end(), text.begin(), text.end());
}

void WireWriter::words(const std::string& text, std::size_t most, std::string_view /*what*/, char mark) {
    std::string shown = text.substr(0, most);
    for (std::size_t n = 0; n < shown.size(); ++n) {
        if (control(shown[n]) && (n != 0 || mark == 0 || shown[n] != mark)) {
            shown[n] = '?';
        }
    }
    put(static_cast<std::uint32_t>(shown.size()), 4);
    out_.insert(out_.end(), shown.begin(), shown.end());
}

// ---- reading ----

void WireReader::fail(std::string why) {
    if (fault_.empty()) {
        fault_ = std::format("{} (byte {})", why, at_);
    }
}

void WireReader::end() {
    if (ok() && left() != 0) {
        fail(std::format("{} bytes behind the end", left()));
    }
}

std::span<const std::uint8_t> WireReader::take(std::size_t size, std::string_view what) {
    if (!ok()) {
        return {};
    }
    if (size > left()) {
        fail(std::format("{} needs {} bytes, {} are left", what, size, left()));
        return {};
    }
    const auto out = data_.subspan(at_, size);
    at_ += size;
    return out;
}

std::uint32_t WireReader::get(std::size_t size, std::string_view what) {
    std::uint32_t value = 0;
    unsigned shift = 0;
    for (const std::uint8_t b : take(size, what)) {
        value |= std::uint32_t{b} << shift;
        shift += 8;
    }
    return value;
}

std::size_t WireReader::size_of(std::size_t most, std::string_view what) {
    const std::size_t size = get(4, what);
    if (ok() && size > most) {
        fail(std::format("{}: {} entries, at most {}", what, size, most));
    }
    if (ok() && size > left()) {
        fail(std::format("{}: {} entries, only {} bytes are left", what, size, left()));
    }
    return ok() ? size : 0;
}

void WireReader::bytes(Bytes& data, std::size_t most, std::string_view what) {
    const auto from = take(size_of(most, what), what);
    data.assign(from.begin(), from.end());
}

void WireReader::exact(std::string& text, std::size_t most, Signs signs, std::string_view what) {
    const auto from = take(size_of(most, what), what);
    text.assign(from.begin(), from.end());
    if (ok() && !signs_allowed(text, signs)) {
        fail(std::format("{} has a sign that no such text has", what));
        text.clear();
    }
}

void WireReader::words(std::string& text, std::size_t most, std::string_view what, char mark) {
    const auto from = take(size_of(most, what), what);
    text.assign(from.begin(), from.end());
    const std::string_view shown = std::string_view{text}.substr(!text.empty() && mark != 0 && text[0] == mark ? 1 : 0);
    if (ok() && !signs_allowed(shown, Signs::printed)) {
        fail(std::format("{} has a control character", what));
        text.clear();
    }
}

}  // namespace openmoo2::net
