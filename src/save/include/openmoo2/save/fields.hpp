// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Every named field of the 1.31 save layout, by region (table) and field name (spec: docs/re/formats/save.md; the
// names are those of original/tools/turncmp/savecmp.py, from which src/save/src/field_tables.cpp is generated).
//
// The typed records of save.hpp name the fields the game code uses; this layer names all of them, also the tail tables
// after the ship table, and reads or writes any of them by name with a range check. A write goes through the typed
// record (so a typed member and the same field read by name always agree) and never touches another byte.
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"

namespace openmoo2::save {

// Value types of the described fields.
enum class FieldKind : std::uint8_t {
    unsigned_int,  // 1..8 bytes little-endian
    signed_int,    // 1..8 bytes little-endian, two's complement
    text,          // NUL-terminated text in a fixed field (Latin-1); `size` includes the terminator
    hex,           // raw bytes shown and set as a hex string of 2 x size digits
};

// One field of a record.
struct FieldDef {
    std::string_view name;
    std::uint32_t offset;  // inside the record
    std::uint16_t size;
    FieldKind kind;
};

// A table of equal records (count 1 for a single block). `start` is the file offset of the first record.
struct RegionDef {
    std::string_view name;
    std::uint32_t start;
    std::uint32_t element_size;
    std::uint32_t count;
    std::span<const FieldDef> fields;
};

// The described regions, and lookup by name.
[[nodiscard]] std::span<const RegionDef> regions() noexcept;
[[nodiscard]] const RegionDef* find_region(std::string_view name) noexcept;
[[nodiscard]] const FieldDef* find_field(const RegionDef& region, std::string_view name) noexcept;

// All fields of one record (names, numbers, texts, hex strings), read through the typed record. Fails when the region
// or the index does not exist or the record lies behind the end of the file (too_short).
[[nodiscard]] Expected<std::vector<FieldValue>, SaveError> describe_region(const SaveFile& save,
                                                                           std::string_view region, std::size_t index,
                                                                           std::string_view file = "<memory>");

// One field of one record, by names and index.
[[nodiscard]] Expected<FieldValue, SaveError> get_field(const SaveFile& save, std::string_view region,
                                                        std::size_t index, std::string_view field,
                                                        std::string_view file = "<memory>");

// Sets a numeric field. Errors (value_out_of_range, unknown_field) name region, index, field, the value and its range.
// Both return the error, or nothing when the field was written.
[[nodiscard]] std::optional<SaveError> set_field(SaveFile& save, std::string_view region, std::size_t index,
                                                 std::string_view field, std::int64_t value,
                                                 std::string_view file = "<memory>");
// Sets a text field, or a hex field from a hex string (exactly 2 x size digits).
[[nodiscard]] std::optional<SaveError> set_field_text(SaveFile& save, std::string_view region, std::size_t index,
                                                      std::string_view field, std::string_view value,
                                                      std::string_view file = "<memory>");

}  // namespace openmoo2::save
