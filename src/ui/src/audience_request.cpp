// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The scene of an empire that comes by itself after a turn and asks something (docs/re/diplomacy-audience.md "An empire
// asks"): the greeting, a click, the request with its answers, then the empire's reply.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "openmoo2/core/german_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/sim/rng.hpp"
#include "openmoo2/ui/audience_screen.hpp"

namespace openmoo2::ui {
namespace {

// Messages of the two text archives and the numbers of the diplomacy messages this file needs.
constexpr std::string_view kTexts = "JIMTEXT.LBX", kTexts2 = "JIMTEXT2.LBX";
constexpr std::size_t kMsgAccusation = 69;  // JIMTEXT2
constexpr std::array kFramed{0x14, 0x16, 0x1D, 0x1F, 0x28, 0x2A, 0x31, 0x33, 0x3A, 0x3C, 0x48, 0x4A, 0x8F, 0x91};
constexpr int kThreat = 0x6A;  // asks as 0x69 does; its own text is never shown
constexpr std::size_t kMsgQuestion = 0x4A, kMsgYes = 0x4F, kMsgNo = 0x50, kMsgExchange = 0x51;
constexpr std::size_t kFirstAppName = 83;
constexpr int kExchangeRequest = 0x65;
constexpr int kNoQuestion = 0x7D;                             // only a click: counts as a refusal
constexpr std::array kReplies{0x25, 0x26, 0x57, 0x58, 0xB3};  // what the empire can say to the answer

}  // namespace

Expected<formats::DiplomacyEntry, std::string> load_diplomacy_message(Assets& assets, int number) {
    const bool framed = std::ranges::find(kFramed, number) != kFramed.end();
    const auto n = static_cast<std::size_t>(framed || number == kThreat ? number - 1 : number);
    const std::string archive = std::format("DIPLOMS{}.LBX", letter_of_language(assets.language()));
    auto bytes = assets.files().entry(archive, n);
    if (!bytes) {
        OPENMOO2_LOG_DEBUG("ui", "diplomacy message {} of {} missing: {}", n, archive, bytes.error());
        return Unexpected<std::string>{bytes.error()};
    }
    auto entry = formats::parse_diplomacy(*bytes, std::format("{}:{}", archive, n));
    if (!entry) {
        OPENMOO2_LOG_DEBUG("ui", "diplomacy message {} of {} not read: {}", n, archive, entry.error().message);
        return Unexpected<std::string>{entry.error().message};
    }
    if (framed) {
        if (const auto accusation = assets.language_message(kTexts2, kMsgAccusation)) {
            for (std::string& text : entry->slots) {
                text += *accusation;
            }
        }
    }
    return std::move(*entry);
}

std::optional<std::string> add_audience_request(Assets& assets, const sim::AudienceView& view,
                                                std::string_view viewer_race, std::string_view other_race,
                                                AudienceArt& art) {
    const auto asked = load_diplomacy_message(assets, view.request.message);
    if (!asked) {
        return asked.error();
    }
    art.friendly[view.request.message] = asked->flag != 0;
    // A sentence with the names in the case it asks for (#1051).
    const auto said = [&](std::string_view text) {
        std::string out = fill_audience_text(text, view, viewer_race, other_race);
        return assets.natural_names() ? inflected_text(out) : out;
    };
    if (asked->used_slots > 0) {
        const auto count = static_cast<std::uint32_t>(asked->used_slots);
        sim::Rng rng(view.request.wording);
        const std::size_t slot = view.pick ? *view.pick % count : rng.rnd(count) - 1;
        art.request_text = said(asked->slots[slot]);
    }
    for (const int n : kReplies) {
        const auto reply = load_diplomacy_message(assets, n);
        if (!reply) {
            return reply.error();
        }
        art.friendly[n] = reply->flag != 0;
        auto& texts = art.replies[n];
        texts.clear();
        for (std::size_t k = 0; k < reply->used_slots; ++k) {
            texts.push_back(said(reply->slots[k]));
        }
    }
    const auto line = [&](std::size_t n) {
        auto text = assets.language_message(kTexts, n);
        return text ? *text : std::string{};
    };
    if (view.request.message == kExchangeRequest) {
        art.request_menu.heading = line(kMsgExchange);
        for (const std::uint16_t app : view.request.techs) {
            const std::size_t at = kFirstAppName + app;
            art.request_menu.entries.push_back(at < art.tech_names.size() ? art.tech_names[at]
                                                                          : std::format("#{}", app));
        }
    } else {
        art.request_menu = {line(kMsgQuestion), {line(kMsgYes), line(kMsgNo)}};
    }
    return std::nullopt;
}

// The greeting makes room for the request and its answers.
void AudienceScreen::open_request() {
    OPENMOO2_LOG_DEBUG("ui", "audience: request message {} of empire {} is put to the player", view_.request.message,
                       view_.empire);
    state_.message = art_->request_text;
    note_mood(view_.request.message);
    request_ = Request::asked;
    if (view_.request.message == kNoQuestion) {
        return;
    }
    state_.closing = false;
    if (view_.request.message == kExchangeRequest) {
        pick_values_.clear();
        for (const std::uint16_t app : view_.request.techs) {
            pick_values_.push_back(app);
        }
        pick_labels_ = art_->request_menu.entries;
        pick_heading_ = art_->request_menu.heading;
        pick_page_ = 0;
        state_.level = AudienceLevel::request;
        fill_pick_page();
        return;
    }
    state_.level = AudienceLevel::request;
    state_.pick = art_->request_menu;
    state_.selected = 1;  // the original starts on the refusal
    forget_mark();
    select_under_pointer();
}

// Sends the answer to the request and shows the empire's reply, if it has one.
Transition AudienceScreen::answer_request(bool accept, std::uint16_t take) {
    if (!handlers_.send) {
        return Transition::pop();
    }
    const sim::CommandResult result = handlers_.send(
        {.player = view_.viewer, .order = sim::AnswerEmpire{.empire = view_.empire, .accept = accept, .take = take}},
        false);
    OPENMOO2_LOG_DEBUG("ui",
                       "audience: request of empire {} answered: accept {}, technology {}: refusal {}, reply {} {}",
                       view_.empire, accept, take, static_cast<int>(result.refusal), result.reply, result.message);
    if (!result.ok() || result.reply == 0) {
        return Transition::pop();
    }
    request_ = Request::answered;
    state_.level = AudienceLevel::main;
    state_.closing = true;
    show_message(result.reply, result.reply_wording);
    return Transition::stay();
}

// True while the answers of a request are on screen.
bool AudienceScreen::question_open() const noexcept {
    return request_ != Request::answered && request_ != Request::greeting && view_.request.message != kNoQuestion;
}

// Keys and clicks of a request: skip the entrance, open the request, answer it, leave.
Transition AudienceScreen::request_event(const InputEvent& event) {
    const bool pressed = event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_down;
    if (event.type == InputEvent::Type::mouse_move || event.type == InputEvent::Type::mouse_down) {
        pointer_ = event.pos;
    }
    if (entrance_runs()) {
        if (pressed) {
            skip_entrance();  // a click or key skips the entrance
        }
        return Transition::stay();
    }
    if (request_ == Request::answered) {
        return pressed ? Transition::pop() : Transition::stay();
    }
    if (request_ == Request::greeting) {
        if (pressed) {
            open_request();
        }
        return Transition::stay();
    }
    if (view_.request.message == kNoQuestion) {
        return pressed ? answer_request(false, 0) : Transition::stay();
    }
    if (event.type == InputEvent::Type::key_down) {
        return event.key == Key::escape ? answer_request(false, 0) : Transition::stay();
    }
    select_under_pointer();
    if (event.type != InputEvent::Type::mouse_down || event.button != MouseButton::left) {
        return Transition::stay();
    }
    if (const std::int32_t under = entry_at(event.pos); under >= 0) {
        const auto i = static_cast<std::size_t>(under);
        if (view_.request.message != kExchangeRequest) {
            return answer_request(i == 0, 0);
        }
        const std::int32_t value = page_values_[i];
        if (value == -1 || value == -2) {  // the page before or the next one
            pick_page_ += value == -2 ? 1 : static_cast<std::size_t>(-1);
            fill_pick_page(true);
            other_line_ += i < page_values_.size() && page_values_[i] == value ? 0 : 1;
            return Transition::stay();
        }
        return answer_request(value >= 0, static_cast<std::uint16_t>(std::max(value, 0)));
    }
    return Transition::stay();
}

}  // namespace openmoo2::ui
