// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's notes on stars of the galaxy map: signs, texts and their line form.
#include "openmoo2/core/map_notes.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2 {
namespace {

struct SignInfo {
    std::string_view key;
    std::string_view name_en;
    std::string_view name_de;
    char letter_en;
    char letter_de;
};

constexpr std::array<SignInfo, kNoteSignCount> kSigns{{
    {"attack", "Attack", "Angreifen", 'A', 'A'},
    {"defend", "Defend", "Verteidigen", 'D', 'V'},
    {"settle", "Settle", "Besiedeln", 'S', 'B'},
    {"avoid", "Avoid", "Meiden", 'X', 'X'},
    {"own", "Note", "Notiz", 'N', 'N'},
}};

const SignInfo& info(NoteSign sign) noexcept {
    return kSigns[std::min(static_cast<std::size_t>(sign), kNoteSignCount - 1)];
}

// Cut to the longest note without splitting a character, control characters and outer blanks removed.
std::string tidy(std::string_view text) {
    std::size_t end = std::min(text.size(), kNoteTextMax);
    while (end > 0 && end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) {
        --end;
    }
    std::string out{text.substr(0, end)};
    for (char& c : out) {
        if ((static_cast<unsigned char>(c) < 0x20 && c != '\n') || c == 0x7F) {
            c = ' ';
        }
    }
    const std::size_t first = out.find_first_not_of(" \n");
    if (first == std::string::npos) {
        return {};
    }
    return out.substr(first, out.find_last_not_of(" \n") - first + 1);
}

// A text as a line of the save: a line break is written "\n", and a backslash that would be read as one is doubled.
std::string on_one_line(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char next = i + 1 < text.size() ? text[i + 1] : ' ';
        if (text[i] == '\n') {
            out += "\\n";
        } else if (text[i] == '\\' && (next == 'n' || next == '\\' || next == '\n')) {
            out += "\\\\";
        } else {
            out += text[i];
        }
    }
    return out;
}

// The way back; other backslashes stay what they are.
std::string from_one_line(std::string_view line) {
    std::string out;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char next = i + 1 < line.size() ? line[i + 1] : ' ';
        if (line[i] == '\\' && (next == 'n' || next == '\\')) {
            out += next == 'n' ? '\n' : '\\';
            ++i;
        } else {
            out += line[i];
        }
    }
    return out;
}

}  // namespace

std::string_view note_sign_key(NoteSign sign) noexcept {
    return info(sign).key;
}

std::optional<NoteSign> note_sign_from_key(std::string_view key) noexcept {
    for (std::size_t i = 0; i < kSigns.size(); ++i) {
        if (kSigns[i].key == key) {
            return static_cast<NoteSign>(i);
        }
    }
    return std::nullopt;
}

std::string_view note_sign_name(NoteSign sign, bool german) noexcept {
    return german ? info(sign).name_de : info(sign).name_en;
}

char note_sign_letter(NoteSign sign, bool german) noexcept {
    return german ? info(sign).letter_de : info(sign).letter_en;
}

void MapNotes::set(MapNote note) {
    if (note.star > kNoteStarMax) {
        return;
    }
    note.text = tidy(note.text);
    OPENMOO2_LOG_TRACE("core", "note set at star {}: sign {}, {} bytes of text", note.star, note_sign_key(note.sign),
                       note.text.size());
    const auto it = std::ranges::lower_bound(notes_, note.star, {}, &MapNote::star);
    if (it != notes_.end() && it->star == note.star) {
        *it = std::move(note);
    } else {
        notes_.insert(it, std::move(note));
    }
}

void MapNotes::erase(std::uint16_t star) {
    OPENMOO2_LOG_TRACE("core", "note erased at star {}", star);
    std::erase_if(notes_, [star](const MapNote& n) { return n.star == star; });
}

const MapNote* MapNotes::at(std::uint16_t star) const noexcept {
    const auto it = std::ranges::lower_bound(notes_, star, {}, &MapNote::star);
    return it != notes_.end() && it->star == star ? &*it : nullptr;
}

std::vector<std::string> MapNotes::to_lines() const {
    std::vector<std::string> lines;
    lines.reserve(notes_.size());
    for (const MapNote& n : notes_) {
        lines.push_back(n.text.empty() ? std::format("{} {}", n.star, note_sign_key(n.sign))
                                       : std::format("{} {} {}", n.star, note_sign_key(n.sign), on_one_line(n.text)));
    }
    return lines;
}

bool MapNotes::add_line(std::string_view line) {
    std::uint16_t star = 0;
    const auto [end, ec] = std::from_chars(line.data(), line.data() + line.size(), star);
    if (ec != std::errc{} || end == line.data() + line.size() || *end != ' ' || star > kNoteStarMax) {
        return false;
    }
    std::string_view rest = line.substr(static_cast<std::size_t>(end - line.data()) + 1);
    const std::size_t blank = rest.find(' ');
    const auto sign = note_sign_from_key(rest.substr(0, blank));
    if (!sign) {
        return false;
    }
    set({.star = star,
         .sign = *sign,
         .text = blank == std::string_view::npos ? std::string{} : from_one_line(rest.substr(blank + 1))});
    return true;
}

}  // namespace openmoo2
