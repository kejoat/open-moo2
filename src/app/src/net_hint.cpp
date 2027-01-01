// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The hint before the first game over a network (net_hint.hpp).
#include "net_hint.hpp"

#include <memory>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/net/word_door.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/message_box.hpp"

namespace openmoo2::app {
namespace {

// Why no game over a network is possible here (net::can_take_part).
ui::Transition cannot_take_part(Session& session) {
    OPENMOO2_LOG_WARN("app",
                      "no network game here: the processor lacks AES, PCLMUL or AVX, or libsodium does not start");
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        return ui::Transition::stay();
    }
    return ui::Transition::push(std::make_unique<ui::NoticeBoxScreen>(
        *art, *fonts,
        render::utf8_to_font_text(session.language == Language::german
                                      ? "Dieser Computer kann nicht über ein Netzwerk spielen: Seinem Prozessor fehlt, "
                                        "was die Verschlüsselung braucht."
                                      : "This computer cannot play over a network: its processor lacks what the "
                                        "encryption needs."),
        ui::kNoticeTextBaseMap));
}

}  // namespace

std::string network_hint_text(Language language) {
    return language == Language::german
               ? "Alles, was über die Leitung geht, ist verschlüsselt. Ihr seht gegenseitig eure Adressen im Netzwerk. "
                 "Der Computer, der das Spiel öffnet, berechnet es und kann alles darin sehen. Windows fragt "
                 "vielleicht, ob OpenMOO2 das Netzwerk benutzen darf: Private Netzwerke genügen, wenn dein Heimnetz "
                 "dort als privat gilt."
               : "Everything that goes over the line is encrypted. Each of you sees the address of the other in the "
                 "network. The computer that opens the game calculates it and can see everything in it. Windows may "
                 "ask whether OpenMOO2 may use the network: private networks are enough if it knows your home network "
                 "as one.";
}

ui::Transition after_network_hint(Session& session, std::function<ui::Transition()> then) {
    if (!(session.can_take_part ? session.can_take_part() : net::can_take_part())) {
        return cannot_take_part(session);
    }
    if (session.network_hint_read) {
        return then();
    }
    auto art = ui::load_notice_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        OPENMOO2_LOG_WARN("app", "the hint about the network is not shown: {}", !art ? art.error() : fonts.error());
        return then();
    }
    const auto words = [german = session.language == Language::german](std::string_view en, std::string_view de) {
        return render::utf8_to_font_text(german ? de : en);
    };
    std::vector<ui::ChoiceOption> go_on{{.text = words("Go on", "Weiter")}};
    return ui::Transition::push(std::make_unique<ui::ChoiceBoxScreen>(
        *art, *fonts,
        ui::ChoiceBoxScreen::Words{
            .title = ui::fitting_box_title(**fonts, words("Playing over a network", "Spielen im Netzwerk")),
            .text = render::utf8_to_font_text(network_hint_text(session.language)),
            .back = words("Back", "Zurück"),
            .next = words("Next", "Weiter")},
        std::move(go_on),
        ui::ChoiceBoxScreen::Hooks{.choose =
                                       [&session, then = std::move(then)](std::size_t /*option*/) {
                                           session.network_hint_read = true;
                                           if (session.on_network_hint) {
                                               session.on_network_hint();  // it does not come again
                                           }
                                           return then();  // what opens takes the place of the box
                                       },
                                   .leave = [] { return ui::Transition::pop(); }}));
}

}  // namespace openmoo2::app
