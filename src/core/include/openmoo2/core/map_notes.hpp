// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The player's own notes on the map (#304, docs/design/find-and-notes.md): one note per star and empire, a sign and a
// short text. Pure data of the Remake: no rule, no random draw; saved in the Remake's own save only (section `note`).
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace openmoo2 {

// The order is the order of the editor's choice and of the file.
enum class NoteSign : std::uint8_t { attack, defend, settle, avoid, own };
inline constexpr std::size_t kNoteSignCount = 5;
inline constexpr std::size_t kNoteTextMax = 60;     // bytes of UTF-8
inline constexpr std::size_t kNoteEmpires = 8;      // one set of notes per empire (hot seat)
inline constexpr std::uint16_t kNoteStarMax = 999;  // more than any galaxy of the Remake has

struct MapNote {
    std::uint16_t star = 0;
    NoteSign sign = NoteSign::own;
    std::string text{};  // UTF-8, may be empty
    friend bool operator==(const MapNote&, const MapNote&) = default;
};

[[nodiscard]] std::string_view note_sign_key(NoteSign sign) noexcept;  // "attack", ...
[[nodiscard]] std::optional<NoteSign> note_sign_from_key(std::string_view key) noexcept;
[[nodiscard]] std::string_view note_sign_name(NoteSign sign, bool german) noexcept;
// The one letter of the mark on the map.
[[nodiscard]] char note_sign_letter(NoteSign sign, bool german) noexcept;

// The notes of one empire, sorted by star.
class MapNotes {
public:
    // Replaces the note of the star; control characters become blanks, a long text is cut on a character border.
    void set(MapNote note);
    void erase(std::uint16_t star);
    [[nodiscard]] const MapNote* at(std::uint16_t star) const noexcept;
    [[nodiscard]] std::span<const MapNote> all() const noexcept { return notes_; }
    [[nodiscard]] bool empty() const noexcept { return notes_.empty(); }

    // `star sign text` per note; bad lines are skipped by add_line.
    [[nodiscard]] std::vector<std::string> to_lines() const;
    bool add_line(std::string_view line);

    friend bool operator==(const MapNotes&, const MapNotes&) = default;

private:
    std::vector<MapNote> notes_{};
};

}  // namespace openmoo2
