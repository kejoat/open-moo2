// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The own names of the switched-on mods (own_names.hpp).
#include "openmoo2/app/own_names.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/data_names.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/core/data_language.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/formats/own_name.hpp"
#include "openmoo2/mods/order.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"

namespace openmoo2::app {
namespace {

// By their place in the name list of the data. Several weapons or ships of a renamed kind have its name, unless the
// mod has a word for them.
ui::Assets::OwnNames by_place(const mods::NameList& names) {
    ui::Assets::OwnNames out;
    for (const auto& [key, name] : names) {
        const auto thing = formats::named_thing(key);
        if (!thing) {
            continue;
        }
        const std::string codes = render::utf8_to_font_text(name);
        if (thing->kind->race) {
            out.races.insert_or_assign(static_cast<std::size_t>(thing->number), codes);
            continue;
        }
        out.things.insert_or_assign(thing->place(), codes);
        if (const auto several = formats::several_of(*thing); several && !names.contains(several->written())) {
            out.things.insert_or_assign(several->place(), codes);
        }
    }
    return out;
}

// Of two mods with the same picture the later one has it.
void use_own_pictures(const ModShelf* shelf, Session& session) {
    ui::Assets::OwnPictures pictures;
    for (const std::size_t i : shelf == nullptr ? std::vector<std::size_t>{} : shelf->order) {
        for (const mods::ModPicture& p : shelf->files[i].read.mod->pictures) {
            if (p.entry) {
                pictures.insert_or_assign({p.archive, p.number}, p.entry);
            }
        }
    }
    const std::size_t count = pictures.size();
    if (session.assets->set_own_pictures(std::move(pictures))) {
        OPENMOO2_LOG_INFO("app", "own pictures of mods: {} take the place of the data's", count);
        session.pictures_changed = true;
    }
}

}  // namespace

bool use_own_names(const Options& options, Session& session, std::chrono::milliseconds patience) {
    if (!session.assets) {
        return false;
    }
    const auto on = [](const std::string& wish) {
        const auto read = ModWish::read(wish);
        return read && read->on;
    };
    if (session.program_is_classic() || options.no_mods ||
        (options.mods.empty() && std::ranges::none_of(session.mods, on))) {
        session.assets->set_own_names({});
        use_own_pictures(nullptr, session);
        return false;
    }
    const ModShelf shelf = look_at_mods(options, session, ModLook::on, std::make_shared<Patience>(patience));
    std::vector<std::shared_ptr<const mods::Mod>> all;
    std::vector<std::size_t> order;
    for (const std::size_t i : shelf.order) {
        order.push_back(all.size());
        all.push_back(shelf.files[i].read.mod);
    }
    // The names stand among those of the data, so they are in the language of the data.
    const std::string_view language = data_language_word(names_language(session)).code;
    ui::Assets::OwnNames names = by_place(mods::own_names(all, order, language));
    const bool held = shelf.folder_held || std::ranges::any_of(shelf.files, [](const ModFile& f) {
                          return f.wanted && std::ranges::any_of(f.read.problems, &package::Problem::held);
                      });
    if (names != session.assets->own_names()) {
        OPENMOO2_LOG_INFO("app", "own names of mods: {} things and {} races have another name, held={}",
                          names.things.size(), names.races.size(), held);
    }
    session.assets->set_own_names(std::move(names));
    use_own_pictures(&shelf, session);
    return held;
}

}  // namespace openmoo2::app
