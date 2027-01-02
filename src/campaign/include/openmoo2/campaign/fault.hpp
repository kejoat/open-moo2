// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The mistakes an author can make without writing a file by hand (#1498). fault_words.hpp has a sentence for each, the
// same in the game, the tool and the campaign editor. Everything else is `none`: a slip in the writing of the file, for
// which the reader has a sentence of its own.
#include <cstdint>

namespace openmoo2::campaign {

// Behind each the values that go with it (Problem::values), in this order.
enum class Fault : std::uint8_t {
    none,
    // the way through the campaign
    no_such_station,        // station; "start", a way of it or a link names it
    circle,                 // station the link leads back to
    never_reached,          // station
    link_never_taken,       // station it leads to, station of the link before it
    nothing_wins,           // -
    victory_leads_nowhere,  // -
    result_leads_nowhere,   // result
    no_way_fits,            // result, "" behind a sequence; every way that is left has a condition
    no_such_result,         // result
    line_without_result,    // result; a line of the page after the map waits for it
    // names inside a map
    no_such_empire,     // empire
    no_such_place,      // place
    no_such_goal,       // goal
    no_such_event,      // event
    no_such_variable,   // variable
    no_such_group,      // group
    no_such_design,     // design
    no_such_scene,      // scene
    same_empire_twice,  // empire
    // a map
    race_taken,            // race, empire
    banner_taken,          // banner, empire
    star_taken,            // place, star, the other place
    place_without_galaxy,  // -
    ends_at_once,          // -
    hold_of_human,         // -
    raid_side,             // design; its kind and "who" do not fit together (#2928)
    empire_word,           // empire; the word means somebody else
    true_at_once,          // goal or failure; "not" of something that is counted from the start of the map on
    start_is_enough,       // goal or failure; it asks for no more than there was at the start
    goal_too_late,         // goal, levels, levels in German; it takes longer than until its last turn
    goal_too_high,         // goal, levels, levels in German; more than the "max" of what is counted
    goal_lost_before,      // goal, levels, levels in German; a defeat that waits for nothing but a turn comes first
    never_again,           // goal; required, and after the first loss nothing ends the map
    nothing_to_bring,      // -; "bring" of a map that no other one comes before
    leader_earlier,        // leader, earlier map
    leader_brought,        // leader
    no_reserve,            // a fleet can be empty on Hard
    officers_stay,         // -; "bring" takes ships, and neither this map nor a later one takes leaders
    // somebody speaks
    scene_never_shown,     // scene
    speaker_between_maps,  // empire, scene; a sequence shows the scene, and no map is there
    speaker_not_on_map,    // empire, scene
    answer_goes_back,      // scene, scene it leads to; that one stands before it, or is the same
    answer_between_maps,   // scene; a sequence shows it, and an answer does or asks for something of a map
    no_last_answer,        // scene; every answer has "again" or "needs"
    no_own_words,          // goal or failure; without "text" the player reads only that there is a condition
    waits_in_circle,       // goal or event; what it waits for waits for it
    waits_for_victory,     // -; an event, a goal or a defeat waits some turns after the only required goal
    scene_not_here,        // scene; a condition of the map waits for it, and the map never shows it
    defeat_untold,         // goal or event; it ends the map as a defeat, and no line of the page says why
    asked_for_alone,       // -; the condition stands without a turn that comes by itself
    // words
    text_missing,             // key, language; in the default language
    text_misspelt,            // key, language, the name in the file that is nearly the same and that nothing uses
    translation_missing,      // key, language
    language_missing,         // language, file; there is no such file
    file_passed_over,         // file
    star_name,                // name, place, longest
    name_cut,                 // key, letters, shown letters
    summary_long,             // key, letters, letters the list shows at once
    title_long,               // key, longest; a title of more signs or with a line break
    text_empty,               // key
    unknown_placeholder,      // key, placeholder
    letters_not_shown,        // key, signs; shown plain or as a question mark
    signs_of_german_letters,  // key, signs; the German game shows an umlaut
    text_too_long,            // key, longest
    not_in_languages,         // language
    no_default_language,      // language
    // sizes
    number_out_of_range,  // field, lowest, highest, value
    text_length,          // field, longest
    list_length,          // field, entries, fewest, most
    file_too_large,       // bytes, most
    // versions
    newer_format,      // format of the file; what is unknown is left out
    other_format,      // format of the file; it cannot be read
    not_playable_yet,  // what, the same in German
    // the editor's own
    cannot_open,  // -; the sentence of the problem says why, in both languages
};

}  // namespace openmoo2::campaign
