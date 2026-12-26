// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Start, events and end of a campaign's script. No Lua in here.
#include "openmoo2/scripting/script_host.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <format>
#include <span>
#include <utility>

#include "openmoo2/core/log.hpp"

namespace openmoo2::scripting {

namespace {

constexpr std::uint32_t kAllEvents = (1U << kEventCount) - 1U;
constexpr std::size_t kMaxDetailBytes = 500;
constexpr std::size_t kMaxTracebackBytes = 2000;

// Length of the UTF-8 character at `at`, 0 if the bytes there are none (overlong forms, surrogates, above U+10FFFF).
std::size_t utf8_length(std::string_view text, std::size_t at) {
    const auto byte = [&](std::size_t i) -> unsigned {
        return i < text.size() ? static_cast<unsigned char>(text[i]) : 0U;
    };
    const auto follows = [&](std::size_t i) { return (byte(i) & 0xC0U) == 0x80U; };
    const unsigned first = byte(at);
    if (first < 0x80U) {
        return 1;
    }
    if (first >= 0xC2U && first <= 0xDFU) {
        return follows(at + 1) ? 2 : 0;
    }
    if (first >= 0xE0U && first <= 0xEFU) {
        const unsigned second = byte(at + 1);
        const bool valid = !(first == 0xE0U && second < 0xA0U) && !(first == 0xEDU && second > 0x9FU);
        return valid && follows(at + 1) && follows(at + 2) ? 3 : 0;
    }
    if (first >= 0xF0U && first <= 0xF4U) {
        const unsigned second = byte(at + 1);
        const bool valid = !(first == 0xF0U && second < 0x90U) && !(first == 0xF4U && second > 0x8FU);
        return valid && follows(at + 1) && follows(at + 2) && follows(at + 3) ? 4 : 0;
    }
    return 0;
}

// The number of a character whose bytes utf8_length() has found to be right.
std::uint32_t code_point(std::string_view bytes) {
    constexpr std::array<std::uint32_t, 5> kFirstBits{0, 0x7F, 0x1F, 0x0F, 0x07};
    std::uint32_t code = static_cast<unsigned char>(bytes[0]) & kFirstBits.at(bytes.size());
    for (const char next : bytes.substr(1)) {
        code = code << 6U | (static_cast<unsigned char>(next) & 0x3FU);
    }
    return code;
}

// First and last number of a group of characters.
struct Group {
    std::uint32_t first = 0;
    std::uint32_t last = 0;
};
constexpr bool within(std::span<const Group> groups, std::uint32_t code) {
    return std::ranges::any_of(groups, [code](Group group) { return code >= group.first && code <= group.last; });
}

// Characters that turn the direction of the writing: an editor shows such a line in another order than Lua reads it.
constexpr std::array<Group, 4> kTurning{{{0x061C, 0x061C}, {0x200E, 0x200F}, {0x202A, 0x202E}, {0x2066, 0x2069}}};

// Characters that end a line or cannot be seen: control characters, spaces without width, fillers of Hangul and Khitan,
// empty Braille, choices of variants, joiners of hieroglyphs, signs for notes and labels, and numbers that are no
// characters.
constexpr std::array<Group, 25> kInvisible{
    {{0x00, 0x1F},       {0x7F, 0x9F},       {0xAD, 0xAD},       {0x034F, 0x034F},   {0x115F, 0x1160},
     {0x17B4, 0x17B5},   {0x180B, 0x180F},   {0x200B, 0x200D},   {0x2028, 0x2029},   {0x2060, 0x2065},
     {0x206A, 0x206F},   {0x2800, 0x2800},   {0x3164, 0x3164},   {0xFDD0, 0xFDEF},   {0xFE00, 0xFE0F},
     {0xFEFF, 0xFEFF},   {0xFFA0, 0xFFA0},   {0xFFF0, 0xFFFB},   {0xFFFE, 0xFFFF},   {0x13430, 0x1343F},
     {0x16FE4, 0x16FE4}, {0x1BCA0, 0x1BCA3}, {0x1D159, 0x1D159}, {0x1D173, 0x1D17A}, {0xE0000, 0xE0FFF}}};

// Those of them that languages and emoji need: Persian, Sinhala and others join and part letters with them, Mongolian,
// Japanese names and emoji choose a form. They change the sign before them, so they belong behind one of these.
constexpr std::array<Group, 5> kJoiners{
    {{0x180B, 0x180D}, {0x180F, 0x180F}, {0x200C, 0x200D}, {0xFE00, 0xFE0F}, {0xE0100, 0xE01EF}}};
constexpr int kMaxJoiners = 2;  // in a row: an emoji with a chosen form that is joined to the next one

// Control characters and the two signs of Unicode that end a line or a paragraph: programs show them in different ways.
constexpr std::array<Group, 3> kControls{{{0x00, 0x1F}, {0x7F, 0x9F}, {0x2028, 0x2029}}};

// What a script text may hold of them, because Lua and every other program read it alike: tab, the line end 0x0A, and
// 0x0D directly in front of 0x0A.
bool plain_space(std::string_view text, std::size_t at) {
    return text[at] == '\t' || text[at] == '\n' || text.substr(at, 2) == "\r\n";
}

// Accents, points and tones that are drawn over or under the letter before them (Latin and Greek, Cyrillic, Hebrew,
// Arabic, Thai, Lao); piles of them cover other lines.
constexpr std::array<Group, 14> kMarks{{{0x0300, 0x036F},
                                        {0x0483, 0x0489},
                                        {0x0591, 0x05BD},
                                        {0x0610, 0x061A},
                                        {0x064B, 0x065F},
                                        {0x06D6, 0x06DC},
                                        {0x0E34, 0x0E3A},
                                        {0x0E47, 0x0E4E},
                                        {0x0EB4, 0x0EBC},
                                        {0x0EC8, 0x0ECE},
                                        {0x1AB0, 0x1AFF},
                                        {0x1DC0, 0x1DFF},
                                        {0x20D0, 0x20FF},
                                        {0xFE20, 0xFE2F}}};
constexpr int kMaxMarks = 6;  // on one letter: languages need up to three or four, six do not reach the next line

// Characters that leave a gap. What stands behind too many of them in one line is out of sight.
constexpr std::array<Group, 9> kBlanks{{{0x09, 0x09},
                                        {0x20, 0x20},
                                        {0xA0, 0xA0},
                                        {0x1680, 0x1680},
                                        {0x2000, 0x200A},
                                        {0x202F, 0x202F},
                                        {0x205F, 0x205F},
                                        {0x3000, 0x3000},
                                        {0x13441, 0x13442}}};
constexpr std::size_t kLeastGap = 8;   // columns in a row; the shorter ones between words do not count
constexpr std::size_t kMaxGaps = 120;  // columns of all gaps of a line together, the one at its beginning too

// The columns that editors show for a blank, at most.
constexpr std::size_t columns(std::uint32_t blank) {
    return blank == '\t' ? 8 : blank == 0x3000U || blank == 0x13441U ? 2 : 1;
}

// Where the bracket stands that would be one sign of Lua together with the one at `at` without the characters between
// them that are not ASCII; npos if there is none. With one that is hardly seen, a line looks like the start or the end
// of a comment and is none. Only behind "--" do two "[" begin a comment; two "]" end one everywhere.
std::size_t parted_bracket(std::string_view text, std::size_t at) {
    std::size_t first = at;
    bool strange = false;
    while (first > 0 && (text[first - 1] == '=' || static_cast<unsigned char>(text[first - 1]) >= 0x80U)) {
        --first;
        strange = strange || text[first] != '=';
    }
    if (!strange || first == 0 || text[first - 1] != text[at]) {
        return std::string_view::npos;
    }
    --first;
    return text[at] == ']' || text.substr(0, first).ends_with("--") ? first : std::string_view::npos;
}

}  // namespace

std::string_view to_string(Fault fault) noexcept {
    switch (fault) {
        case Fault::none:
            return "none";
        case Fault::error:
            return "error in the script";
        case Fault::instructions:
            return "too much work";
        case Fault::memory:
            return "too much memory";
    }
    return "?";
}

std::string check_script_text(std::string_view text) {
    if (text.size() > kMaxScriptBytes) {
        return std::format("the script has {} bytes, at most {} are allowed", text.size(), kMaxScriptBytes);
    }
    if (text.starts_with('\x1b')) {
        return "the script is compiled code, only text is allowed";
    }
    std::size_t gap = 0;   // columns of blanks in a row until here
    std::size_t gaps = 0;  // columns of the wide gaps before it in this line
    int marks = 0;         // since the last letter
    int joiners = 0;       // since the last character that is seen
    bool carrier = false;  // whether that one is no ASCII and no blank, so that a joiner may follow
    for (std::size_t at = 0; at < text.size();) {
        if (text[at] == '\0') {
            return std::format("the script has a zero byte at {}", at);
        }
        const std::size_t length = utf8_length(text, at);
        if (length == 0) {
            return std::format("the script is not valid UTF-8 at byte {}", at);
        }
        const std::uint32_t code = code_point(text.substr(at, length));
        if (within(kTurning, code)) {
            return std::format("the script has a character that turns the writing at byte {} (U+{:04X}); leave it out",
                               at, code);
        }
        if (within(kControls, code) && !plain_space(text, at)) {
            return std::format("the script has a control character at byte {} (U+{:04X})", at, code);
        }
        const bool joiner = within(kJoiners, code);
        joiners = joiner ? joiners + 1 : 0;
        if (joiner ? !carrier || joiners > kMaxJoiners : within(kInvisible, code) && !plain_space(text, at)) {
            return std::format("the script has a character that nobody sees at byte {} (U+{:04X})", at, code);
        }
        if (within(kMarks, code)) {
            if (++marks > kMaxMarks) {
                return std::format("the script has more than {} accents on one letter at byte {}", kMaxMarks, at);
            }
        } else if (!joiner) {
            marks = 0;
        }
        if (code == '[' || code == ']') {
            if (const std::size_t first = parted_bracket(text, at); first != std::string_view::npos) {
                return std::format(
                    "the script has two brackets at byte {} that look like the {} of a comment and are none; "
                    "put a space between them",
                    first, code == '[' ? "start" : "end");
            }
        }
        const bool blank = within(kBlanks, code);
        carrier = joiner || (code >= 0x80U && !blank);
        if (code == '\n') {
            gap = 0;
            gaps = 0;
        } else if (blank) {
            gap += columns(code);
        } else if (code != '\r') {
            gaps += gap >= kLeastGap ? gap : 0;
            gap = 0;
            if (gaps > kMaxGaps) {
                return std::format(
                    "the script has gaps of {} columns in the line before byte {}, at most {} are allowed", gaps, at,
                    kMaxGaps);
            }
        }
        at += length;
    }
    return {};
}

std::string clean_text(std::string_view text, std::size_t max_bytes) {
    std::string out;
    std::size_t at = 0;
    int marks = 0;  // since the last letter
    while (at < text.size() && at < max_bytes) {
        const std::size_t length = utf8_length(text, at);
        if (length == 0) {
            out += std::format("\\x{:02x}", static_cast<unsigned char>(text[at]));
            ++at;
            continue;
        }
        const std::uint32_t code = code_point(text.substr(at, length));
        marks = within(kMarks, code) ? marks + 1 : 0;
        if (!within(kInvisible, code) && !within(kTurning, code) && marks <= kMaxMarks) {
            out += text.substr(at, length);
        } else {
            out += code < 0x80U ? std::format("\\x{:02x}", code) : std::format("\\u{{{:x}}}", code);
        }
        at += length;
    }
    return at < text.size() ? out + std::format("...({} bytes)", text.size()) : out;
}

std::string describe(const ScriptStop& stop) {
    return std::format("script stopped in turn {} at {}: {}", stop.turn, to_string(stop.event), to_string(stop.fault));
}

ScriptHost::~ScriptHost() {
    if (gone_ != nullptr) {
        *gone_ = true;
    }
}

std::string ScriptHost::start(GameMode mode, std::string text, ScriptEngine& engine, const Limits& limits) {
    if (gone_ != nullptr) {
        OPENMOO2_LOG_ERROR("scripting", "script not started: the last one is still busy; start it after notify()");
        return "another script is still busy";
    }
    events_ = 0;
    own_events_ = 0;
    engine_ = nullptr;
    text_.clear();
    limits_ = {};
    state_ = {};
    detail_.clear();
    printed_ = 0;
    if (mode == GameMode::classic) {
        return "Classic runs no scripts";
    }
    if (std::string why = check_script_text(text); !why.empty()) {
        OPENMOO2_LOG_ERROR("scripting", "script not started: {}", why);
        return why;
    }
    EngineResult result;
    try {
        result = engine.load(text, limits);
    } catch (const std::exception& error) {
        result = {.fault = Fault::error, .message = std::format("the script cannot be run: {}", error.what())};
    }
    if (result.fault != Fault::none) {
        detail_ = clean_text(result.message, kMaxDetailBytes);
        OPENMOO2_LOG_ERROR("scripting", "script not started: {}: {}; {}", to_string(result.fault), detail_,
                           clean_text(result.traceback, kMaxTracebackBytes));
        return std::format("the script cannot be used: {}", to_string(result.fault));
    }
    engine_ = &engine;
    text_ = std::move(text);
    limits_ = limits;
    own_events_ = result.events & kAllEvents;
    events_ = own_events_;
    OPENMOO2_LOG_INFO("scripting", "script started: {} bytes, events {:#x}, {} instructions", text_.size(), events_,
                      result.instructions);
    return {};
}

void ScriptHost::restore(ScriptState state) {
    if (gone_ != nullptr) {
        OPENMOO2_LOG_ERROR("scripting",
                           "state of a script not taken over: the script is busy; restore it after notify()");
        return;
    }
    state_ = state;
    state_.instructions = std::min(state_.instructions, limits_.instructions_per_turn);
    state_.messages = std::min(state_.messages, limits_.messages_per_turn);
    state_.commands = std::min(state_.commands, limits_.commands_per_turn);
    events_ = state_.stop ? 0 : own_events_;  // a stop that came after this state is taken back, too
    if (state_.stop) {
        if (state_.stop->fault == Fault::none || state_.stop->fault > Fault::memory) {
            state_.stop->fault = Fault::error;
        }
        if (static_cast<std::size_t>(state_.stop->event) >= kEventCount) {
            state_.stop->event = Event::turn_start;
        }
    }
}

void ScriptHost::dispatch(const EventInfo& event, CampaignAccess& campaign) {
    if (gone_ != nullptr) {
        // A command of the script caused this moment. Answering it here could go round in circles for ever.
        OPENMOO2_LOG_WARN("scripting", "event {} in turn {} dropped: the script is still busy", to_string(event.event),
                          event.turn);
        return;
    }
    if (event.turn != state_.turn) {
        state_ = {.turn = event.turn};  // a new turn: all counts from 0 (a stopped script never comes here)
        printed_ = 0;
    }
    const std::uint64_t used = std::min(state_.instructions + kEventCost, limits_.instructions_per_turn);
    Limits limits = limits_;
    limits.instructions = std::min(limits.instructions, limits_.instructions_per_turn - used);
    limits.print_lines = std::min(limits.print_lines, limits_.print_lines_per_turn - printed_);
    if (limits_.instructions_per_turn - used < kLeastInstructions) {
        stop(Fault::instructions, event,
             std::format("more than {} instructions in one turn", limits_.instructions_per_turn), "");
        return;
    }

    // Busy until this function is left, on every way out: a turn that the player drops while an order is carried out
    // leaves by an exception of the program's own, which is no std::exception and goes on from here. When the host
    // itself went away in the meantime (`gone`), nothing of it may be touched: another one may stand in its place.
    struct Busy {
        Busy(bool*& place, bool& gone) : place_(place), gone_(gone) { place_ = &gone_; }
        Busy(const Busy&) = delete;
        Busy& operator=(const Busy&) = delete;
        ~Busy() {
            if (!gone_) {
                place_ = nullptr;
            }
        }

    private:
        bool*& place_;
        bool& gone_;
    };
    bool gone = false;
    const Busy busy(gone_, gone);
    ApiSession session(campaign, limits_.messages_per_turn - state_.messages,
                       limits_.commands_per_turn - state_.commands);
    EngineResult result;
    try {
        result = engine_->run(text_, event, session, limits);
    } catch (const std::exception& error) {
        result = {.fault = Fault::error, .message = std::format("the script cannot be run: {}", error.what())};
    }
    if (gone) {
        return;
    }
    // At most the limit, although the last look at the count comes a little late: restore() must change nothing.
    state_.instructions = used + std::min(result.instructions, limits_.instructions_per_turn - used);
    printed_ += std::min(result.printed, limits.print_lines);
    if (result.fault != Fault::none) {
        stop(result.fault, event, result.message, result.traceback);
        return;
    }
    state_.messages += static_cast<std::uint32_t>(session.messages());
    state_.commands += static_cast<std::uint32_t>(session.commands().size());

    // Only now, after the script has ended well, its commands reach the game, in their order.
    OPENMOO2_LOG_DEBUG("scripting", "event {} in turn {}: {} commands, {} instructions", to_string(event.event),
                       event.turn, session.commands().size(), result.instructions);
    try {
        for (const Command& command : session.commands()) {
            const std::string why = campaign.apply(command);
            if (gone) {
                OPENMOO2_LOG_INFO("scripting",
                                  "the script went away with its order {}; what it ordered after it is dropped",
                                  info(command.function).name);
                return;
            }
            if (!why.empty()) {
                OPENMOO2_LOG_WARN("scripting", "command {} in turn {} refused: {}", info(command.function).name,
                                  event.turn, clean_text(why, kMaxDetailBytes));
            }
        }
    } catch (const std::exception& error) {
        if (gone) {
            OPENMOO2_LOG_ERROR("scripting", "a command of a script that went away with it could not be carried out: {}",
                               log::untrusted(error.what(), kMaxDetailBytes));
            return;
        }
        stop(Fault::error, event, std::format("a command could not be carried out: {}", error.what()), "");
        return;
    }
}

void ScriptHost::stop(Fault fault, const EventInfo& event, std::string_view message, std::string_view traceback) {
    events_ = 0;
    state_.stop = ScriptStop{.fault = fault, .event = event.event, .turn = event.turn};
    detail_ = clean_text(message, kMaxDetailBytes);
    OPENMOO2_LOG_ERROR("scripting", "{}; the game goes on without it: {}; {}", describe(*state_.stop), detail_,
                       clean_text(traceback, kMaxTracebackBytes));
}

}  // namespace openmoo2::scripting
