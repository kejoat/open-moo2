// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/editor/advice.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <utility>

#include "openmoo2/campaign/texts.hpp"

namespace openmoo2::editor {
namespace {

constexpr int kHoldTurns = 5;  // a system is held so long before it counts
constexpr int kSurvive = 60;   // turns to last, and what a larger galaxy adds
constexpr int kSurviveMore = 20;
constexpr int kMoney = 500;
constexpr int kFewNear = 3;       // so few good planets near home are little room
constexpr int kManyNear = 8;      // and so many are much
constexpr int kCloseBy = 4;       // turns to a neighbour who will be there early
constexpr int kFirstColony = 25;  // turns until a second system can be had at all
// Measured with the computer in the player's place (tests/app/editor_numbers_data_test.cpp): three systems by turn 86
// in half of the galaxies, by turn 127 in nine of ten.
constexpr int kEachSystem = 40;
constexpr int kMuchRoom = 8;  // so many systems near home ask for one more

int in_tens(int value) {
    return (value + 9) / 10 * 10;
}
std::string pick(bool german, std::string_view en, std::string_view de) {
    return std::string{german ? de : en};
}
const Rival* rival_of(const Plan& plan, std::string_view id) {
    const auto found = std::ranges::find(plan.rivals, id, &Rival::id);
    return found == plan.rivals.end() ? nullptr : &*found;
}

// ---- numbers from the galaxy ----
int fitting_systems(const GalaxyFacts& galaxy) {
    const Neighbourhood near = look_around(galaxy);
    return std::min(near.near >= kMuchRoom ? 4 : 3, std::max(near.systems, 1));
}
int turns_for_systems(int systems) {
    return kEachSystem * systems;
}
int turns_for_star(const GalaxyFacts& galaxy, int star) {
    return in_tens(kFirstColony + 2 * turns_between(galaxy, home_of(galaxy, 0), star));
}
int fitting_until(const Task& t, const GalaxyFacts& galaxy) {
    const int turns = t.card == Card::hold     ? turns_for_systems(t.count) + t.hold
                      : t.card == Card::settle ? turns_for_star(galaxy, t.star)
                                               : 0;
    return std::min(turns, kMostTurns);
}
int fitting_count(const Task& t, const Plan& plan, const GalaxyFacts& galaxy) {
    return t.card == Card::hold      ? fitting_systems(galaxy)
           : t.card == Card::survive ? kSurvive + kSurviveMore * plan.size
           : t.card == Card::money   ? kMoney
                                     : 1;
}

std::vector<int> taken_stars(const Plan& plan, std::string_view but = {}) {
    std::vector<int> out;
    for (const Task& t : plan.tasks) {
        if (t.card == Card::settle && t.id != but) {
            out.push_back(t.star);
        }
    }
    for (const Site& s : plan.places) {  // a star has one name, whoever speaks of it
        out.push_back(s.star);
    }
    return out;
}
bool free_to_settle(const GalaxyFacts& galaxy, int star) {
    return star >= 0 && static_cast<std::size_t>(star) < galaxy.stars.size() &&
           galaxy.stars[static_cast<std::size_t>(star)].can_be_settled() &&
           galaxy.stars[static_cast<std::size_t>(star)].home < 0;
}

// ---- names for places; every one fits a star (campaign::kStarNameLetters) ----
struct TwoWords {
    std::string_view en, de;
};
constexpr std::array<TwoWords, kMostTasks> kPlaceNames{{{"The Gate", "Das Tor"},
                                                        {"The Harbour", "Der Hafen"},
                                                        {"The Lookout", "Die Warte"},
                                                        {"The Refuge", "Die Zuflucht"},
                                                        {"The Crossing", "Die Furt"}}};

// ---- the program's own texts, by card ----
struct CardWords {
    TwoWords begin, end;
};
constexpr std::array<CardWords, kCards> kCardWords{{
    {{"These stars belong to nobody yet. Make them ours, and see to it that they stay ours.",
      "Noch gehören diese Sterne niemandem. Mach sie zu unseren, und sorge dafür, dass sie es bleiben."},
     {"Our flags stand where we put them. Nobody asks any more whose stars these are.",
      "Unsere Fahnen stehen, wo wir sie gesetzt haben. Niemand fragt mehr, wem diese Sterne gehören."}},
    {{"One star out there is worth more than all the others. Found a colony there before somebody else does.",
      "Ein Stern dort draußen ist mehr wert als alle anderen. Gründe dort eine Kolonie, bevor es ein anderer tut."},
     {"The first houses stand, and in the evening there is light behind the windows. We have arrived.",
      "Die ersten Häuser stehen, und abends brennt Licht hinter den Fenstern. Wir sind angekommen."}},
    {{"As long as they rule out there, there will be no peace. Put an end to their empire.",
      "Solange sie dort draußen herrschen, gibt es keinen Frieden. Mach ihrem Reich ein Ende."},
     {"Their last world has fallen. It is quiet out there, for the first time in many years.",
      "Ihre letzte Welt ist gefallen. Dort draußen ist es still, zum ersten Mal seit vielen Jahren."}},
    {{"Alone we are not strong enough. Win them over, with patience and good reasons.",
      "Allein sind wir nicht stark genug. Gewinne sie für uns, mit Geduld und guten Gründen."},
     {"Two signatures on one sheet. From today nobody stands alone any more.",
      "Zwei Unterschriften auf einem Blatt. Ab heute steht niemand mehr allein."}},
    {{"Others are after us, and help is far away. Hold out until it comes.",
      "Andere haben es auf uns abgesehen, und Hilfe ist weit weg. Halte durch, bis sie kommt."},
     {"We are still here. That is more than anybody had expected.",
      "Wir sind noch da. Das ist mehr, als irgendjemand erwartet hat."}},
    {{"Everything has its price, freedom too. Fill our treasury.",
      "Alles hat seinen Preis, auch die Freiheit. Fülle unsere Schatzkammer."},
     {"The treasury is full. Now others ask us whether we have time for them.",
      "Die Schatzkammer ist voll. Jetzt fragen die anderen uns, ob wir Zeit für sie haben."}},
}};
constexpr CardWords kNoCard{
    {"The story begins here.", "Hier beginnt die Geschichte."},
    {"It is done.", "Es ist geschafft."},
};

// The cards the story is about: those of the goals that must be reached, each once, at most two.
std::vector<const CardWords*> story_of(const Plan& plan) {
    std::vector<const CardWords*> out;
    for (const Task& t : plan.tasks) {
        const CardWords* words = t.card == Card::by_hand ? nullptr : &kCardWords[static_cast<std::size_t>(t.card)];
        if (t.must && words != nullptr && out.size() < 2 && std::ranges::find(out, words) == out.end()) {
            out.push_back(words);
        }
    }
    if (out.empty()) {
        out.push_back(&kNoCard);
    }
    return out;
}

// Turns before which a task cannot come true: the ways of the first ships, for so many systems the nearest ones.
int least_turns(const Task& t, const GalaxyFacts& galaxy) {
    const int own = home_of(galaxy, 0);
    if (t.card == Card::settle) {
        return turns_between(galaxy, own, t.star);
    }
    if (t.card != Card::hold) {
        return 1;
    }
    std::vector<int> ways;
    for (int s = 0; s < static_cast<int>(galaxy.stars.size()); ++s) {
        if (s != own && galaxy.stars[static_cast<std::size_t>(s)].can_be_settled()) {
            ways.push_back(turns_between(galaxy, own, s));
        }
    }
    std::ranges::sort(ways);
    const auto more = static_cast<std::size_t>(std::max(t.count - 1, 0));  // the first one is home
    const int way = more == 0 || ways.empty() ? 1 : ways[std::min(more, ways.size()) - 1];
    return way + t.hold - 1;
}

// The star of another galaxy that takes the place of this one: a home stays the home of the same empire (`seat` is its
// number there, -1 none), any other goes to the nearest one at the same place of the picture that nobody has yet.
int star_like(const GalaxyFacts& before, const GalaxyFacts& now, int star, int seat, const std::vector<int>& taken) {
    if (star < 0 || static_cast<std::size_t>(star) >= before.stars.size()) {
        return fitting_star(now, taken);
    }
    const StarFact& was = before.stars[static_cast<std::size_t>(star)];
    if (const int home = seat >= 0 ? home_of(now, seat) : -1; home >= 0) {
        return home;
    }
    int best = -1;
    std::int64_t least = 0;
    for (int s = 0; s < static_cast<int>(now.stars.size()); ++s) {
        const StarFact& is = now.stars[static_cast<std::size_t>(s)];
        if (is.home >= 0 || (was.can_be_settled() && !is.can_be_settled()) ||
            std::ranges::find(taken, s) != taken.end()) {
            continue;
        }
        constexpr std::int64_t kFine = 1000;
        const std::int64_t x = is.x * kFine / std::max(now.width, 1) - was.x * kFine / std::max(before.width, 1);
        const std::int64_t y = is.y * kFine / std::max(now.height, 1) - was.y * kFine / std::max(before.height, 1);
        if (const std::int64_t far = x * x + y * y; best < 0 || far < least) {
            best = s;
            least = far;
        }
    }
    return best;
}

// The number the empire that lives at a star has after a change of the opponents; -1 = nobody, or it is gone. An
// opponent is known by its id: one that is taken away moves all behind it up by one.
int seat_after(const Plan& from, const Plan& to, const GalaxyFacts& before, int star) {
    if (star < 0 || static_cast<std::size_t>(star) >= before.stars.size()) {
        return -1;
    }
    const int seat = before.stars[static_cast<std::size_t>(star)].home;
    if (seat <= 0 || static_cast<std::size_t>(seat) > from.rivals.size()) {
        return seat;
    }
    const auto r = std::ranges::find(to.rivals, from.rivals[static_cast<std::size_t>(seat) - 1].id, &Rival::id);
    if (r != to.rivals.end()) {
        return static_cast<int>(r - to.rivals.begin()) + 1;
    }
    return to.rivals.size() == from.rivals.size() ? seat : -1;  // another one in the same seat: its home takes over
}

// Whether a star is the same one in both galaxies, whoever lives there.
bool same_star(const GalaxyFacts& a, const GalaxyFacts& b, int star) {
    if (star < 0 || static_cast<std::size_t>(star) >= std::min(a.stars.size(), b.stars.size())) {
        return false;
    }
    const StarFact& x = a.stars[static_cast<std::size_t>(star)];
    const StarFact& y = b.stars[static_cast<std::size_t>(star)];
    return x.x == y.x && x.y == y.y && x.spectral == y.spectral;
}

}  // namespace

std::string trimmed(std::string_view text) {
    const std::size_t from = text.find_first_not_of(' ');
    return from == std::string_view::npos ? std::string{}
                                          : std::string{text.substr(from, text.find_last_not_of(' ') - from + 1)};
}

bool can_sign(const GalaxyFacts& galaxy, std::size_t rival) noexcept {
    const auto refuses = [&](std::size_t empire) {
        return empire < galaxy.no_treaties.size() && galaxy.no_treaties[empire];
    };
    return !refuses(0) && !refuses(rival + 1);
}

std::optional<Task> new_task(Card card, const Plan& plan, const GalaxyFacts& galaxy, bool german) {
    constexpr std::array<std::string_view, kCards> kIds{"hold", "settle", "destroy", "ally", "survive", "money"};
    if (card == Card::by_hand) {
        return std::nullopt;
    }
    std::vector<std::string> ids;
    std::ranges::transform(plan.tasks, std::back_inserter(ids), &Task::id);
    Task out;
    out.card = card;
    out.id = free_id(kIds[static_cast<std::size_t>(card)], ids);
    out.count = fitting_count(out, plan, galaxy);
    if (card == Card::hold) {
        out.hold = kHoldTurns;
    }
    if (card == Card::destroy || card == Card::ally) {
        if (plan.rivals.empty()) {
            return std::nullopt;
        }
        // One nobody has a goal of this kind about yet, if there is one; for a treaty one who signs.
        const auto fits = [&](std::size_t i) { return card != Card::ally || can_sign(galaxy, i); };
        for (std::size_t i = 0; i < plan.rivals.size(); ++i) {
            const std::string& id = plan.rivals[i].id;
            const bool used =
                std::ranges::any_of(plan.tasks, [&](const Task& t) { return t.card == card && t.rival == id; });
            if (fits(i) && (out.rival.empty() || !used)) {
                out.rival = id;
                if (!used) {
                    break;
                }
            }
        }
        if (out.rival.empty()) {
            return std::nullopt;
        }
    }
    if (card == Card::settle) {
        out.star = fitting_star(galaxy, taken_stars(plan));
        if (out.star < 0) {
            return std::nullopt;
        }
        std::vector<std::string> places, names;
        for (const Task& t : plan.tasks) {
            if (t.card == Card::settle) {
                places.push_back(t.place);
                names.push_back(t.name);
            }
        }
        for (const Site& s : plan.places) {
            places.push_back(s.id);
        }
        out.name = own_place_name(german, {names.begin(), names.end()});
        out.place = free_id("place", places);
    }
    out.until = fitting_until(out, galaxy);
    return out;
}

Plan fitted(const Plan& from, Plan to, const GalaxyFacts& before, const GalaxyFacts& now) {
    std::erase_if(to.tasks, [&](const Task& t) {
        return (t.card == Card::destroy || t.card == Card::ally) && rival_of(to, t.rival) == nullptr;
    });
    for (std::size_t i = 0; i < to.rivals.size(); ++i) {
        to.rivals[i].home = to.rivals[i].strength == Strength::strong ? home_of(now, static_cast<int>(i) + 1) : -1;
    }
    // Other opponents have other homes, also where the stars are the same ones.
    const bool other = before.fingerprint != now.fingerprint ||
                       !std::ranges::equal(from.rivals, to.rivals, {}, &Rival::id, &Rival::id);
    // The places the events speak of go along, one after the other: no two at one star.
    std::vector<int> taken;
    for (const Task& t : to.tasks) {
        if (t.card == Card::settle && same_star(before, now, t.star)) {
            taken.push_back(t.star);
        }
    }
    for (Site& s : to.places) {
        const auto at = static_cast<std::size_t>(s.star);
        const bool home = s.star >= 0 && at < before.stars.size() && before.stars[at].home >= 0;
        // An ordinary place leaves a star where somebody lives now: a home has a place of its own.
        const bool lived_in = s.star >= 0 && at < now.stars.size() && now.stars[at].home >= 0;
        if (other &&
            (home || lived_in || !same_star(before, now, s.star) || std::ranges::find(taken, s.star) != taken.end())) {
            s.star = std::max(star_like(before, now, s.star, seat_after(from, to, before, s.star), taken), 0);
        }
        taken.push_back(s.star);
    }
    for (Task& t : to.tasks) {
        const auto was = std::ranges::find(from.tasks, t.id, &Task::id);
        if (was == from.tasks.end()) {
            continue;  // new_task() has just chosen its numbers
        }
        const bool count_is_ours = t.count == was->count && was->count == fitting_count(*was, from, before);
        const bool until_is_ours = t.until == was->until && was->until == fitting_until(*was, before);
        const bool at_home = t.star >= 0 && static_cast<std::size_t>(t.star) < before.stars.size() &&
                             before.stars[static_cast<std::size_t>(t.star)].home >= 0;
        if (t.card == Card::settle && other &&
            (at_home || !(same_star(before, now, t.star) && free_to_settle(now, t.star)))) {
            const std::vector<int> others = taken_stars(to, t.id);
            const int seat = seat_after(from, to, before, t.star);
            t.star = std::max(at_home ? star_like(before, now, t.star, seat, others) : fitting_star(now, others), 0);
        }
        if (count_is_ours) {
            t.count = fitting_count(t, to, now);
        }
        if (until_is_ours) {
            t.until = fitting_until(t, now);
        }
    }
    // A star that has a place already needs no second one for the ships of a strong opponent.
    for (Rival& r : to.rivals) {
        r.place.clear();
        for (const Site& s : to.places) {
            r.place = r.home >= 0 && s.star == r.home ? s.id : r.place;
        }
        for (const Task& t : to.tasks) {
            r.place = r.home >= 0 && t.card == Card::settle && t.star == r.home ? t.place : r.place;
        }
    }
    return to;
}

std::string galaxy_words(const GalaxyFacts& galaxy, bool german) {
    const Neighbourhood near = look_around(galaxy);
    std::string out;
    if (near.neighbour >= 0) {
        out = pick(
            german, std::format("Your neighbour is {} turn{} away. ", near.neighbour, near.neighbour == 1 ? "" : "s"),
            std::format("Dein Nachbar ist {} Spielz{} entfernt. ", near.neighbour, near.neighbour == 1 ? "ug" : "üge"));
    }
    out += near.good_near == 1
               ? pick(german, "One good planet is nearer to you than to him. ",
                      "Ein guter Planet liegt näher bei dir als bei ihm. ")
               : pick(german, std::format("{} good planets are nearer to you than to him. ", near.good_near),
                      std::format("{} gute Planeten liegen näher bei dir als bei ihm. ", near.good_near));
    if (near.good_near < kFewNear) {
        return out + pick(german, "That is little room: a hard map.", "Das ist wenig Platz: eine schwere Karte.");
    }
    if (near.neighbour >= 0 && near.neighbour <= kCloseBy) {
        return out + pick(german, "You will meet early: a map for a fight.",
                          "Ihr trefft euch früh: eine Karte für den Kampf.");
    }
    if (near.good_near >= kManyNear) {
        return out + pick(german, "That is much room: a quiet beginning.", "Das ist viel Platz: ein ruhiger Anfang.");
    }
    return out + pick(german, "That suits a quick map.", "Das passt zu einer schnellen Karte.");
}

std::string star_words(const GalaxyFacts& galaxy, int star, bool german, bool changed_later) {
    if (star < 0 || static_cast<std::size_t>(star) >= galaxy.stars.size()) {
        return {};
    }
    const StarFact& s = galaxy.stars[static_cast<std::size_t>(star)];
    if (s.home == 0) {
        return pick(german, "The home of the player.", "Die Heimat des Spielers.");
    }
    const int turns = turns_between(galaxy, home_of(galaxy, 0), star);
    std::string out = pick(german, std::format("{} turn{} from the player. ", turns, turns == 1 ? "" : "s"),
                           std::format("{} Spielz{} vom Spieler entfernt. ", turns, turns == 1 ? "ug" : "üge"));
    if (s.home > 0) {
        return out + pick(german, "The home of an opponent.", "Die Heimat eines Gegners.");
    }
    if (!s.can_be_settled()) {
        return out + pick(german, "Nothing to settle.", "Nichts zu besiedeln.");
    }
    out += s.good == 0 ? pick(german, "No good planet", "Kein guter Planet")
           : s.good == 1
               ? pick(german, "One good planet", "Ein guter Planet")
               : pick(german, std::format("{} good planets", s.good), std::format("{} gute Planeten", s.good));
    out +=
        changed_later ? pick(german, " before what happens at the start.", " vor dem, was am Anfang passiert.") : ".";
    return s.guarded ? out + pick(german, " A monster is there.", " Ein Monster ist dort.") : out;
}

bool fair_galaxy(const GalaxyFacts& galaxy) {
    const Neighbourhood near = look_around(galaxy);
    return near.good_near >= kFewNear && (near.neighbour < 0 || near.neighbour > kCloseBy);
}

std::string own_title(std::string_view language) {
    return language == "de" ? "Meine Kampagne" : "My campaign";
}

std::string own_place_name(bool german, const std::set<std::string>& taken) {
    for (const TwoWords& words : kPlaceNames) {
        if (std::string name = pick(german, words.en, words.de); !taken.contains(name)) {
            return name;
        }
    }
    for (std::size_t n = kPlaceNames.size() + 1;; ++n) {
        if (std::string name = std::format("{} {}", pick(german, "Star", "Stern"), n); !taken.contains(name)) {
            return name;
        }
    }
}

std::string own_begin(const Plan& plan) {
    const bool german = plan.language == "de";
    std::string out = plan.rivals.size() > 1
                          ? pick(german, "We are not alone. Others have found these stars as we have.",
                                 "Wir sind nicht allein. Auch andere haben diese Sterne gefunden.")
                          : pick(german, "We are not alone. Another race has found these stars as we have.",
                                 "Wir sind nicht allein. Auch ein anderes Volk hat diese Sterne gefunden.");
    for (const CardWords* words : story_of(plan)) {
        out += "\n\n" + pick(german, words->begin.en, words->begin.de);
    }
    return out;
}

std::string own_end(const Plan& plan) {
    const bool german = plan.language == "de";
    std::string out;
    for (const CardWords* words : story_of(plan)) {
        out += (out.empty() ? "" : "\n\n") + pick(german, words->end.en, words->end.de);
    }
    return out;
}

// As own_end() makes them: the words of one card, of two different ones, or those without a card alone. The same
// sentence twice is the work of an author.
bool is_own_end(std::string_view words, bool german) {
    constexpr std::string_view kBetween = "\n\n";
    if (words == pick(german, kNoCard.end.en, kNoCard.end.de)) {
        return true;
    }
    const auto card_of = [&](std::string_view part) {
        return std::ranges::find_if(
            kCardWords, [&](const CardWords& card) { return pick(german, card.end.en, card.end.de) == part; });
    };
    const std::size_t gap = words.find(kBetween);
    const auto first = card_of(words.substr(0, gap));
    if (first == kCardWords.end() || gap == std::string_view::npos) {
        return first != kCardWords.end();
    }
    const auto second = card_of(words.substr(gap + kBetween.size()));
    return second != kCardWords.end() && second != first;
}

std::vector<Piece> sentence_of(const Task& t, const Plan& plan, const std::vector<std::string>& rivals, bool german) {
    using enum FieldKind;
    std::vector<Piece> out;
    const auto say = [&](std::string_view en, std::string_view de) { out.push_back({pick(german, en, de)}); };
    const auto field = [&](FieldKind kind, std::string text) { out.push_back({std::move(text), kind}); };
    const auto rival_name = [&] {
        const auto found = std::ranges::find(plan.rivals, t.rival, &Rival::id);
        const auto at = static_cast<std::size_t>(found - plan.rivals.begin());
        // A race that is left open is a thing of the sentence, not the word of the lamp: "with a random race".
        if (at < plan.rivals.size() && plan.rivals[at].race < 0) {
            return pick(german, "a random race",
                        t.card == Card::ally ? "einem zufälligen Volk" : "ein zufälliges Volk");
        }
        return at < rivals.size() ? rivals[at] : std::string{"?"};
    };
    const auto turns = [&](int n) {
        return pick(german, std::format("{} turn{}", n, n == 1 ? "" : "s"),
                    std::format("{} {}", n, n == 1 ? "Spielzug" : "Spielzüge"));
    };
    say("The player", "Der Spieler");
    field(must, t.must ? pick(german, "must", "muss") : pick(german, "may", "kann"));
    switch (t.card) {
        case Card::hold:
            say("hold", "");
            field(count, pick(german, std::format("{} system{}", t.count, t.count == 1 ? "" : "s"),
                              std::format("{} System{}", t.count, t.count == 1 ? "" : "e")));
            say("for", "");
            field(hold, turns(t.hold));
            say(",", "lang halten,");
            break;
        case Card::settle:
            say("have a colony at", "dort eine Kolonie haben:");
            field(star, t.name.empty() ? pick(german, "this star", "diesem Stern") : t.name);
            say(",", ",");
            break;
        case Card::destroy:
            say("destroy this empire:", "dieses Reich vernichten:");
            field(rival, rival_name());
            say(",", ",");
            break;
        case Card::ally: {
            say("have this treaty:", "diesen Vertrag haben:");
            const TwoWords name = t.treaty == sim::TreatyKind::alliance   ? TwoWords{"alliance", "Bündnis"}
                                  : t.treaty == sim::TreatyKind::trade    ? TwoWords{"trade", "Handel"}
                                  : t.treaty == sim::TreatyKind::research ? TwoWords{"research", "Forschung"}
                                                                          : TwoWords{"non-aggression", "Nichtangriff"};
            field(treaty, pick(german, name.en, name.de));
            say("with", "mit");
            field(rival, rival_name());
            say(",", ",");
            break;
        }
        case Card::survive:
            say("last until", "durchhalten bis");
            field(count, pick(german, std::format("turn {}", t.count), std::format("Spielzug {}", t.count)));
            say(".", ".");
            return out;
        case Card::money:
            say("save", "");
            field(count, std::format("{} BC", t.count));
            say(",", "ansparen,");
            break;
        case Card::by_hand:
            out.erase(out.begin(), out.end());
            say("A goal with more in it. The page \"Goals and events\" shows all of it.",
                "Ein Ziel, in dem mehr steckt. Die Seite \"Ziele und Ereignisse\" zeigt alles.");
            return out;
    }
    field(until, t.until > 0
                     ? pick(german, std::format("until turn {}", t.until), std::format("bis Spielzug {}", t.until))
                     : pick(german, "at any time", "irgendwann"));
    say(".", ".");
    std::erase_if(out, [](const Piece& p) { return p.text.empty(); });
    return out;
}

std::optional<NumberField> number_of(const Task& t, FieldKind field) {
    switch (field) {
        case FieldKind::count:
            return NumberField{t.count, 1,
                               t.card == Card::hold      ? kMostSystems
                               : t.card == Card::survive ? kMostTurns
                                                         : kMostMoney};
        case FieldKind::hold:
            return NumberField{t.hold, 1, kMostTurns};
        case FieldKind::until:
            return NumberField{t.until, 0, kMostTurns};
        default:
            return std::nullopt;
    }
}

Task with_number(Task t, FieldKind field, int value) {
    if (const auto number = number_of(t, field)) {
        int& to = field == FieldKind::count ? t.count : field == FieldKind::hold ? t.hold : t.until;
        to = std::clamp(value, number->least, number->most);
    }
    return t;
}

Task stepped(const Task& t, FieldKind field, int by, bool large, const Plan& plan) {
    Task out = t;
    if (const auto number = number_of(t, field)) {
        const bool money = t.card == Card::money && field == FieldKind::count;
        const int step = (money ? 50 : 1) * (large ? 10 : 1);
        return with_number(t, field, number->value + by * step);
    }
    // The next of a few, after the last the first again.
    const auto next = [by](std::size_t at, std::size_t count) {
        return (at + count + (by < 0 ? count - 1 : std::size_t{1})) % count;
    };
    if (field == FieldKind::must) {
        out.must = !t.must;
    } else if (field == FieldKind::treaty) {
        constexpr std::array kKinds{sim::TreatyKind::alliance, sim::TreatyKind::non_aggression, sim::TreatyKind::trade,
                                    sim::TreatyKind::research};
        const auto at = static_cast<std::size_t>(std::ranges::find(kKinds, t.treaty) - kKinds.begin());
        out.treaty = kKinds[next(at % kKinds.size(), kKinds.size())];
    } else if (field == FieldKind::rival && !plan.rivals.empty()) {
        const auto at =
            static_cast<std::size_t>(std::ranges::find(plan.rivals, t.rival, &Rival::id) - plan.rivals.begin());
        out.rival = plan.rivals[next(at % plan.rivals.size(), plan.rivals.size())].id;
    }
    return out;
}

std::vector<Advice> all_advice(const Plan& plan, const GalaxyFacts& galaxy) {
    std::vector<Advice> out;
    const auto changed = [&](const Task& task) {
        Plan to = plan;
        *std::ranges::find(to.tasks, task.id, &Task::id) = task;
        return to;
    };
    if (plan.title.empty()) {
        Plan named = plan;
        named.title = own_title(plan.language);
        out.push_back({.kind = Advice::Kind::stop,
                       .text = {"Your campaign has no name yet.", "Deine Kampagne hat noch keinen Namen."},
                       .repaired = std::move(named),
                       .button = {"Name it", "Benennen"},
                       .about = Advice::About::title});
    }
    // The map needs a goal in any case; it need not be one that must be reached when an event can win the map.
    if (plan.tasks.empty() || (!plan.other_victory && std::ranges::none_of(plan.tasks, &Task::must))) {
        Plan won = plan;
        if (const auto first = std::ranges::find_if(won.tasks, [](const Task& t) { return t.card != Card::by_hand; });
            first != won.tasks.end()) {
            first->must = true;
        } else if (auto task = new_task(Card::hold, plan, galaxy, plan.language == "de")) {
            won.tasks.push_back(std::move(*task));
        }
        out.push_back({.kind = Advice::Kind::stop,
                       .text = {"Nobody can win this map yet: it needs something the player must do.",
                                "Diese Karte kann noch niemand gewinnen: Es fehlt etwas, das der Spieler tun muss."},
                       .repaired = std::move(won),
                       .button = {"Add it", "Ergänzen"},
                       .about = Advice::About::victory});
    }
    const Neighbourhood near = look_around(galaxy);
    for (std::size_t number = 0; number < plan.tasks.size(); ++number) {
        const Task& t = plan.tasks[number];
        if (t.card == Card::settle) {
            if (const std::string fault = campaign::star_name_fault(trimmed(t.name), false); !fault.empty()) {
                Task named = t;
                named.name = pick(plan.language == "de", kPlaceNames[0].en, kPlaceNames[0].de);
                out.push_back(
                    {.kind = Advice::Kind::stop,
                     .text = {std::format("A star needs a name of 1 to {} letters.", campaign::kStarNameLetters),
                              std::format("Ein Stern braucht einen Namen mit 1 bis {} Buchstaben.",
                                          campaign::kStarNameLetters)},
                     .repaired = changed(named),
                     .button = {"Name it", "Benennen"},
                     .task = t.id,
                     .about = Advice::About::star_name});
            }
            // Two goals may be about one place, but two places cannot have one star. A home can be conquered. Of two
            // goals the first is told: once it has moved, the other one is right.
            const bool twice =
                std::ranges::any_of(
                    plan.tasks.begin() + static_cast<std::ptrdiff_t>(number), plan.tasks.end(),
                    [&](const Task& o) { return o.card == Card::settle && o.place != t.place && o.star == t.star; }) ||
                std::ranges::find(plan.places, t.star, &Site::star) != plan.places.end();
            const bool home = t.star >= 0 && static_cast<std::size_t>(t.star) < galaxy.stars.size() &&
                              galaxy.stars[static_cast<std::size_t>(t.star)].home >= 0;
            if (twice || (!home && !free_to_settle(galaxy, t.star))) {
                Task moved = t;
                moved.star = fitting_star(galaxy, taken_stars(plan, t.id));
                out.push_back(
                    {.kind = Advice::Kind::stop,
                     .text = twice ? Words{"One star has two names here. Choose another one for this goal.",
                                           "Ein Stern hat hier zwei Namen. Wähle für dieses Ziel einen anderen."}
                                   : Words{std::format("\"{}\" cannot be settled. Choose another star.", t.name),
                                           std::format("\"{}\" lässt sich nicht besiedeln. Wähle einen anderen Stern.",
                                                       t.name)},
                     .repaired = moved.star >= 0 ? std::optional{changed(moved)} : std::nullopt,
                     .button = {"Move it", "Verlegen"},
                     .task = t.id,
                     .about = Advice::About::star,
                     .field = FieldKind::star});
                continue;  // how long the way there takes is another matter on another star
            }
        }
        if (t.card == Card::hold && t.count > near.systems) {
            Task less = t;
            less.count = std::min(fitting_systems(galaxy), std::max(near.systems, 1));
            out.push_back({.kind = Advice::Kind::look,
                           .text = {std::format("Systems you can settle in this galaxy: {}. The goal asks for {}.",
                                                near.systems, t.count),
                                    std::format("Besiedelbare Systeme in dieser Galaxie: {}. Das Ziel verlangt {}.",
                                                near.systems, t.count)},
                           .repaired = changed(less),
                           .button = {std::format("Take {}", less.count), std::format("{} nehmen", less.count)},
                           .task = t.id,
                           .about = Advice::About::goal,
                           .field = FieldKind::count});
            continue;  // with fewer systems the time is another one, too
        }
        if (t.card == Card::ally) {
            const auto rival =
                static_cast<std::size_t>(std::ranges::find(plan.rivals, t.rival, &Rival::id) - plan.rivals.begin());
            if (!can_sign(galaxy, rival)) {
                // Another opponent who signs, else this one as an enemy.
                Task other = t;
                other.card = Card::destroy;
                for (std::size_t i = 0; i < plan.rivals.size(); ++i) {
                    if (can_sign(galaxy, i)) {
                        other.card = Card::ally;
                        other.rival = plan.rivals[i].id;
                        break;
                    }
                }
                out.push_back({.kind = Advice::Kind::look,
                               .text = {"These two races sign no treaties with each other except peace.",
                                        "Diese beiden Völker schließen keine Verträge miteinander, nur Frieden."},
                               .repaired = changed(other),
                               .button = other.card == Card::ally ? Words{"Another one", "Ein anderer"}
                                                                  : Words{"Destroy it", "Vernichten"},
                               .task = t.id,
                               .about = Advice::About::goal,
                               .field = FieldKind::rival});
                continue;
            }
        }
        if (const int least = least_turns(t, galaxy); t.until > 0 && t.until < least) {
            Task later = t;
            later.until = std::max(fitting_until(t, galaxy), least);
            out.push_back(
                {.kind = Advice::Kind::look,
                 .text = {std::format("That takes {} turns at least, but the time ends with turn {}.", least, t.until),
                          std::format("Das dauert mindestens {} Spielzüge, die Zeit endet aber mit Spielzug {}.", least,
                                      t.until)},
                 .repaired = changed(later),
                 .button = {std::format("Turn {}", later.until), std::format("Spielzug {}", later.until)},
                 .task = t.id,
                 .about = Advice::About::goal,
                 .field = FieldKind::until});
        }
    }
    return out;
}

Advice advice_for(const Plan& plan, const GalaxyFacts& galaxy) {
    std::vector<Advice> all = all_advice(plan, galaxy);
    if (all.empty()) {
        return {.kind = Advice::Kind::fine, .text = {"No mistake found.", "Kein Fehler gefunden."}};
    }
    const auto stop = std::ranges::find(all, Advice::Kind::stop, &Advice::kind);
    return std::move(stop != all.end() ? *stop : all.front());
}

}  // namespace openmoo2::editor
