// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The mistakes an author can make without writing a file by hand (#1498). The reader names them beside its sentence, so
// the campaign editor can say them in its own words (openmoo2/editor/plain_words.hpp). Everything else is `none`: a
// slip in the writing of the file, for which the reader's sentence is the right one.
#include <cstdint>

namespace openmoo2::campaign {

// Behind each the values that go with it (Problem::values), in this order.
enum class Fault : std::uint8_t {
    none,
    // the way through the campaign
    no_such_station,        // station; "start", a way of it or a link names it
    circle,                 // station the link leads back to
    never_reached,          // station
    nothing_wins,           // -
    victory_leads_nowhere,  // -
    result_leads_nowhere,   // result
    no_such_result,         // result
    // names inside a map
    no_such_empire,     // empire
    no_such_place,      // place
    no_such_goal,       // goal
    no_such_variable,   // variable
    no_such_group,      // group
    no_such_design,     // design
    same_empire_twice,  // empire
    // a map
    race_taken,            // race, empire
    banner_taken,          // banner, empire
    star_taken,            // place, star, the other place
    place_without_galaxy,  // -
    ends_at_once,          // -
    hold_of_human,         // -
    // words
    text_missing,         // key, language; in the default language
    translation_missing,  // key, language
    star_name,            // name, place, longest
    name_cut,             // key, letters, shown letters
    unknown_placeholder,  // key, placeholder
    text_too_long,        // key, longest
    not_in_languages,     // language
    no_default_language,  // language
    // sizes
    number_out_of_range,  // field, lowest, highest, value
    text_length,          // field, longest
    list_length,          // field, entries, fewest, most
    file_too_large,       // bytes, most
    // versions
    newer_format,      // format of the file; what is unknown is left out
    other_format,      // format of the file; it cannot be read
    not_playable_yet,  // what
    // the editor's own
    cannot_open,  // -; the sentence of the problem says why, in both languages
};

}  // namespace openmoo2::campaign
