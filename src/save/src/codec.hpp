// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Internal: one typed record <-> its bytes (used by the field access in fields.cpp). Not part of the public API.
#include <cstdint>
#include <span>
#include <string>

#include "openmoo2/save/save.hpp"

namespace openmoo2::save::detail {

// The record's bytes: `raw` with the typed members written over it. `problem` (when not null) receives the first
// member that does not fit its field (text too long or with a NUL inside).
[[nodiscard]] Bytes encode_record(const SaveHeader& r, std::string* problem = nullptr);
[[nodiscard]] Bytes encode_record(const Colony& r, std::string* problem = nullptr);
[[nodiscard]] Bytes encode_record(const Planet& r, std::string* problem = nullptr);
[[nodiscard]] Bytes encode_record(const Star& r, std::string* problem = nullptr);
[[nodiscard]] Bytes encode_record(const Player& r, std::string* problem = nullptr);
[[nodiscard]] Bytes encode_record(const Ship& r, std::string* problem = nullptr);

// A typed record from its bytes (exactly the record size).
void decode_record(std::span<const std::uint8_t> bytes, SaveHeader& out);
void decode_record(std::span<const std::uint8_t> bytes, Colony& out);
void decode_record(std::span<const std::uint8_t> bytes, Planet& out);
void decode_record(std::span<const std::uint8_t> bytes, Star& out);
void decode_record(std::span<const std::uint8_t> bytes, Player& out);
void decode_record(std::span<const std::uint8_t> bytes, Ship& out);

}  // namespace openmoo2::save::detail
