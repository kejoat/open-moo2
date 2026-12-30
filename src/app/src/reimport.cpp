// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/app/reimport.hpp"

#include <format>
#include <string>
#include <string_view>
#include <utility>

#include "game_inputs.hpp"
#include "openmoo2/app/campaign_editor.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/app/first_start.hpp"
#include "openmoo2/app/import_screen.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/platform/dialogs.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/message_box.hpp"

namespace openmoo2::app {
namespace {

// The import screen and everything it needs (its flow with the worker, the system dialogs), as one screen.
class ReimportScreen final : public ui::Screen {
public:
    ReimportScreen(FlowConfig config, platform::Window* window, std::function<void()> restart, bool game_saved,
                   std::function<void(DataLanguage)> keep_texts)
        : window_(window),
          language_(config.language),
          texts_(config.data_language),
          flow_(std::move(config)),
          restart_(std::move(restart)) {
        OPENMOO2_LOG_DEBUG("app", "import screen for another copy of the game");
        ImportScreenHost host;
        host.game_saved = game_saved;
        host.data_language = texts_;
        host.keep_data_language = std::move(keep_texts);
        const Language language = language_;
        if (window_ != nullptr) {
            host.choose_folder = [this] { dialog_.open_folder(*window_, {}); };
            host.choose_image = [this, language] {
                dialog_.open_file(
                    *window_, language == Language::german ? "Disc-Abbilder und Patches" : "Disc images and patches",
                    "iso;cue;bin;img;ccd;mds;mdf;zip", {});
            };
            host.poll_dialog = [this]() -> std::optional<std::filesystem::path> {
                if (auto answer = dialog_.take()) {
                    if (!answer->error.empty()) {
                        OPENMOO2_LOG_WARN("app", "file dialog: {}", answer->error);
                        flow_.tell(FlowNotice::dialog_failed);
                    }
                    return answer->path;
                }
                return std::nullopt;
            };
        }
        host.leave = [] { return ui::Transition::pop(); };
        host.start_game = [this] {
            OPENMOO2_LOG_DEBUG("app", "another copy imported: the program restarts");
            restart_();
            return ui::Transition::quit();
        };
        screen_ = std::make_unique<ImportScreen>(flow_, language, std::move(host));
        flow_.search();
    }

    [[nodiscard]] std::string_view name() const noexcept override { return "import"; }
    // That of the screen inside.
    [[nodiscard]] std::int64_t shown_page() const override { return screen_->shown_page(); }
    ui::Transition handle(const ui::InputEvent& event) override { return screen_->handle(event); }
    ui::Transition tick() override { return screen_->tick(); }
    void draw(ui::Surface& surface) override { screen_->draw(surface); }
    void pass_unseen() override { screen_->pass_unseen(); }
    [[nodiscard]] ui::ClickSound click_sound(render::Point) const override { return ui::ClickSound::none; }
    [[nodiscard]] const ImportScreen& inner() const noexcept { return *screen_; }

private:
    platform::Window* window_;
    platform::FileDialog dialog_;
    Language language_;
    DataLanguage texts_;
    ImportFlow flow_;
    std::function<void()> restart_;
    std::unique_ptr<ImportScreen> screen_;
};

}  // namespace

// The import screen as a screen of the running program.
std::unique_ptr<ui::Screen> make_reimport_screen(FlowConfig config, platform::Window* window,
                                                 std::function<void()> restart, bool game_saved,
                                                 std::function<void(DataLanguage)> keep_texts) {
    return std::make_unique<ReimportScreen>(std::move(config), window, std::move(restart), game_saved,
                                            std::move(keep_texts));
}

// The rules of an imported save are being asked: nothing was played, and a save would never ask again (#1216).
static bool rules_are_asked(const Session& session) {
    return !session.rules_window.expired() && nothing_played(session);
}

std::string reimport_question(const Session& session) {
    const bool de = session.language == Language::german;
    const std::string_view end = de ? "Brichst du auf dem nächsten Bildschirm ab, ändert sich nichts."
                                    : "If you cancel on the next screen, nothing changes.";
    if (!session.in_game) {
        return std::format("{} {}",
                           de ? "Eine andere Kopie der Spieldaten wählen? Nach dem Import startet das Programm neu."
                              : "Choose another copy of the game data? The program restarts after the import.",
                           end);
    }
    if (session.door) {
        return std::format(
            "{} {}",
            de ? "Eine andere Kopie der Spieldaten wählen? Nach dem Import startet das Programm neu. Das "
                 "Netzwerkspiel läuft am anderen Computer weiter, tritt ihm danach wieder bei."
               : "Choose another copy of the game data? The program restarts after the import. The "
                 "network game goes on at the other computer; join it again afterwards.",
            end);
    }
    if (campaign_forbids_saving(session)) {
        return std::format(
            "{} {} {}", de ? "Eine andere Kopie der Spieldaten wählen?" : "Choose another copy of the game data?",
            campaign_saving_text(session),
            de ? "Nach dem Import startet das Programm neu, das laufende Spiel ist dann verloren. " + std::string{end}
               : "After the import the program restarts, and the running game is lost. " + std::string{end});
    }
    if (rules_are_asked(session)) {
        return std::format("{} {}",
                           de ? "Eine andere Kopie der Spieldaten wählen? Nach dem Import startet das Programm neu. "
                                "Lade den Spielstand danach noch einmal, dann fragt er wieder nach den Regeln."
                              : "Choose another copy of the game data? The program restarts after the import. Load "
                                "the save again afterwards, and it asks for its rules again.",
                           end);
    }
    return std::format("{} {}",
                       de ? "Eine andere Kopie der Spieldaten wählen? Das laufende Spiel wird vorher auf Platz 10 "
                            "gespeichert (automatischer Spielstand), nach dem Import startet das Programm neu."
                          : "Choose another copy of the game data? The running game is saved to slot 10 first "
                            "(auto-save), and the program restarts after the import.",
                       end);
}

// Asks whether to import another copy of the game; saves a running game first.
ui::Transition ask_reimport(Session& session, const Options& options, platform::Window& window,
                            std::function<void()> restart, DataLanguage texts,
                            std::function<void(DataLanguage)> keep_texts) {
    const bool de = session.language == Language::german;
    if (!session.assets) {
        return ui::Transition::stay();
    }
    auto art = ui::load_confirm_box_art(*session.assets);
    auto fonts = session.assets->fonts();
    if (!art || !fonts) {
        return cannot_open(session, !art ? art.error() : fonts.error());
    }
    FlowConfig config;
    config.data_dir = first_start_data_dir(options);
    config.language = session.language;
    config.data_language = texts;
    const std::string text = render::utf8_to_font_text(reimport_question(session));
    auto open = [config, restart, keep_texts, &window](bool saved) mutable {
        return ui::Transition::push(
            make_reimport_screen(std::move(config), &window, std::move(restart), saved, std::move(keep_texts)));
    };
    auto question = std::make_unique<ui::ConfirmBoxScreen>(*art, *fonts, text, nullptr,
                                                           ui::box_text_base(ui::kQuestionKindBase, 0));
    question->set_beside_game();
    // The answer comes through the follow-up: it replaces the box by the next one (or the screen), without a gap.
    auto save_game = [&session, de, art = *art, fonts = *fonts, open]() mutable -> ui::Transition {
        if (session.in_game && !session.door && !campaign_forbids_saving(session) && !rules_are_asked(session)) {
            if (const std::string err = write_auto_save(session); !err.empty()) {
                OPENMOO2_LOG_WARN("app", "the game could not be saved before another copy is chosen: {}", err);
                auto again = std::make_unique<ui::ConfirmBoxScreen>(
                    art, fonts,
                    render::utf8_to_font_text(
                        std::format("{} {}", auto_not_saved_text(session), de ? "Trotzdem weiter?" : "Go on anyway?")),
                    nullptr, ui::box_text_base(ui::kQuestionKindBase, 0));
                again->set_beside_game();
                again->set_weighs();  // YES loses what was played since the last save
                again->set_follow_up([open](bool go) mutable {
                    OPENMOO2_LOG_DEBUG("app", "go on without saving: {}", go);
                    return go ? open(false) : ui::Transition::stay();
                });
                return ui::Transition::push(std::move(again));
            }
            return open(true);
        }
        return open(false);
    };
    question->set_follow_up([&session, art = *art, fonts = *fonts, save_game](bool yes) mutable -> ui::Transition {
        OPENMOO2_LOG_DEBUG("app", "another copy of the game: yes={}", yes);
        if (!yes) {
            return ui::Transition::stay();
        }
        // The program begins anew: what the campaign editor could not save would be gone without a word (#1638).
        if (const std::string lost = save_open_editor(session); !lost.empty()) {
            auto editor = std::make_unique<ui::ConfirmBoxScreen>(art, fonts, render::utf8_to_font_text(lost), nullptr,
                                                                 ui::box_text_base(ui::kQuestionKindBase, 0));
            editor->set_beside_game();
            editor->set_weighs();  // YES loses the last changes
            editor->set_follow_up([save_game](bool go) mutable { return go ? save_game() : ui::Transition::stay(); });
            return ui::Transition::push(std::move(editor));
        }
        return save_game();
    });
    return ui::Transition::push(std::move(question));
}

}  // namespace openmoo2::app
