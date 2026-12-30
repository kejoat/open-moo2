// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "word_door.hpp"

#include <algorithm>
#include <utility>

namespace trial {

using openmoo2::net::Connection;

// ---- the host ----

struct WordHost::Visitor {
    std::string address{};
    std::unique_ptr<ProvenConnection> line{};
};

namespace {

// A proven line with the number of its seat.
class Seated final : public Connection {
public:
    Seated(std::unique_ptr<ProvenConnection> line, int seat) : line_(std::move(line)), seat_(seat) {}
    void send(std::span<const std::uint8_t> packet) override { line_->send(packet); }
    std::optional<std::vector<std::uint8_t>> receive() override { return line_->receive(); }
    std::size_t largest_packet() const noexcept override { return line_->largest_packet(); }
    bool open() const noexcept override { return line_->open(); }
    void close() override { line_->close(); }
    [[nodiscard]] int seat() const noexcept { return seat_; }

private:
    std::unique_ptr<ProvenConnection> line_;
    int seat_;
};

}  // namespace

WordHost::WordHost(openmoo2::net::Connector& below, ProvenConnection::Clock clock, Address address,
                   ProvenConnection::Grow grow)
    : below_(below), clock_(std::move(clock)), address_(std::move(address)), grow_(std::move(grow)) {}
WordHost::~WordHost() = default;

std::optional<Known> WordHost::new_word() const {
    std::string taken;
    for (const auto& [number, seat] : seats_) {
        if (seat.word) {
            taken.push_back(static_cast<char>(seat.word->name[0]));
        }
    }
    std::string word = make_word(taken);
    auto out = known_from_word(word);
    sodium_memzero(word.data(), word.size());
    return out;
}

std::string WordHost::offer(int seat) {
    if (sodium_init() < 0) {
        return {};
    }
    seats_[seat] = {};
    seats_[seat].word = new_word();
    return word(seat).value_or("");
}
bool WordHost::keep(int seat, const Known& secret) {
    const auto twin = [&](const auto& s) {
        return s.first != seat && s.second.secret && s.second.secret->name == secret.name;
    };
    if (!secret.seat_secret() || std::ranges::any_of(seats_, twin)) {
        return false;
    }
    seats_[seat] = {};
    seats_[seat].secret = secret;
    return true;
}
WordHost::Offer WordHost::offer_of(int seat) const {
    const auto found = seats_.find(seat);
    if (found == seats_.end()) {
        return Offer::none;
    }
    return found->second.word ? Offer::waits : found->second.closed ? Offer::closed : Offer::used;
}
int WordHost::wrong_tries(int seat) const {
    const auto found = seats_.find(seat);
    return found == seats_.end() ? 0 : found->second.wrong;
}
void WordHost::take_back(int seat) {
    seats_.erase(seat);
}
std::optional<std::string> WordHost::word(int seat) const {
    const auto found = seats_.find(seat);
    if (found == seats_.end() || !found->second.word) {
        return std::nullopt;
    }
    const Data letters = found->second.word->data();
    return std::string(letters.begin(), letters.end());
}
std::optional<Known> WordHost::secret(int seat) const {
    const auto found = seats_.find(seat);
    return found == seats_.end() ? std::nullopt : found->second.secret;
}
std::optional<int> WordHost::seat_of(const Connection& line) {
    const auto* seated = dynamic_cast<const Seated*>(&line);
    return seated != nullptr ? std::optional{seated->seat()} : std::nullopt;
}

std::optional<Known> WordHost::find(const Name& name) const {
    for (const auto& [number, seat] : seats_) {
        if (seat.word && seat.word->name == name) {
            return seat.word;
        }
        if (seat.secret && seat.secret->name == name) {
            return seat.secret;
        }
    }
    return std::nullopt;
}
std::optional<int> WordHost::seat_with(const Known& known) const {
    for (const auto& [number, seat] : seats_) {
        if ((seat.word && seat.word->same(known)) || (seat.secret && seat.secret->same(known))) {
            return number;
        }
    }
    return std::nullopt;
}

void WordHost::count_wrong(const std::string& address, const Known& used) {
    if (!wrong_.contains(address) && wrong_.size() >= kMostAddresses) {
        wrong_.erase(std::ranges::min_element(wrong_, {}, [](const auto& w) { return w.second.last; }));
    }
    Wrong& his = wrong_[address];
    ++his.times;
    his.last = clock_();
    // Nobody can guess the secret of a seat; only a word is worth less with every try.
    if (const auto number = used.word() ? seat_with(used) : std::nullopt) {
        Seat& seat = seats_[*number];
        if (++seat.wrong >= kWrongOfWord) {
            seat.word.reset();
            seat.closed = true;
        }
    }
}
bool WordHost::shut_out(const std::string& address) {
    const auto found = wrong_.find(address);
    if (found == wrong_.end()) {
        return false;
    }
    if (clock_() - found->second.last >= kWrongTime) {
        wrong_.erase(found);
        return false;
    }
    return found->second.times >= kWrongOfAddress;
}

bool WordHost::make_room() {
    // Whoever has shown his proof or named the secret of a seat is safe, but only the newest lines of each seat: the
    // name of a secret goes over the line openly, and somebody with a seat could fill all places with his own.
    std::map<int, int> sure;
    std::map<std::string, std::vector<std::size_t>> from;
    std::size_t most = 0;
    for (std::size_t n = visitors_.size(); n-- > 0;) {  // the newest first
        const Visitor& v = *visitors_[n];
        const bool knows = v.line->agreed() || v.line->comes_back();
        const auto seat = knows ? seat_with(v.line->used()) : std::nullopt;
        if (seat && ++sure[*seat] <= kSureOfSeat) {
            continue;
        }
        auto& his = from[v.address];
        his.push_back(n);
        most = std::max(most, his.size());
    }
    // The address with the most lines gives way. So nobody needs a fixed number, which would let one at the guest's own
    // address push him out.
    std::vector<std::size_t> any;
    for (const auto& [address, lines] : from) {
        if (lines.size() == most) {
            any.insert(any.end(), lines.begin(), lines.end());
        }
    }
    if (any.empty()) {
        return false;
    }
    const std::size_t goes = any[randombytes_uniform(static_cast<std::uint32_t>(any.size()))];
    visitors_[goes]->line->refuse(End::busy);
    visitors_.erase(visitors_.begin() + static_cast<std::ptrdiff_t>(goes));
    return true;
}

// Whoever has come gets a place among those without a proof, or hears why not.
void WordHost::let_visitors_in() {
    for (std::size_t n = 0; n < kMostUnproven; ++n) {
        auto line = below_.accept();
        if (!line) {
            return;
        }
        auto visitor = std::make_unique<Visitor>();
        visitor->address = address_(*line);
        // After too many wrong words no word is heard from an address. The secret of a seat cannot be guessed: whoever
        // has one comes back, whatever others at his address have typed.
        const auto finds = [this, his = visitor.get()](const Name& name) {
            const auto known = find(name);
            if ((!known || known->word()) && shut_out(his->address)) {  // asked at the name and at the proof
                his->line->refuse(End::busy);
            }
            return known;
        };
        visitor->line = std::make_unique<ProvenConnection>(std::move(line), finds, clock_, grow_);
        if (visitors_.size() >= kMostUnproven && !make_room()) {
            visitor->line->refuse(End::busy);
            continue;
        }
        visitors_.push_back(std::move(visitor));
    }
}

// He has proved it to the end: his line with his seat. Null when the seat was taken back, or somebody else has used
// the word just before.
std::unique_ptr<Connection> WordHost::give_on(Visitor& visitor) {
    const auto number = seat_with(visitor.line->used());
    if (!number) {
        visitor.line->close();
        return nullptr;
    }
    Seat& seat = seats_[*number];
    if (visitor.line->used().word()) {
        seat.secret = visitor.line->follows();
        // Only a word clears the address, because it works once: whoever comes back with his secret again and again
        // could go on guessing at the words of others in between.
        wrong_.erase(visitor.address);
    }
    seat.word.reset();  // it has done its work
    seat.wrong = 0;
    seat.closed = false;
    return std::make_unique<Seated>(std::move(visitor.line), *number);
}

// First everybody who is there says what he has to say, then new ones come in: else a stream of strangers could push
// out a guest whose next packet is here already.
std::unique_ptr<Connection> WordHost::accept() {
    for (std::size_t n = 0; n < visitors_.size();) {
        ProvenConnection& line = *visitors_[n]->line;
        const bool agreed_before = line.agreed();
        line.work();
        if (line.agreed() && !agreed_before && line.used().word()) {
            if (const auto number = seat_with(line.used())) {
                seats_[*number].secret = line.follows();  // he may have it already when his line breaks now
            }
        }
        if (line.why() == End::no && !line.proven()) {
            ++n;
            continue;
        }
        const auto visitor = std::move(visitors_[n]);
        visitors_.erase(visitors_.begin() + static_cast<std::ptrdiff_t>(n));
        if (line.why() == End::wrong_word) {
            count_wrong(visitor->address, line.used());
        }
        if (line.proven()) {
            if (auto out = give_on(*visitor)) {
                return out;
            }
        }
    }
    let_visitors_in();
    return nullptr;
}

openmoo2::Expected<std::string, std::string> WordHost::listen() {
    if (!can_take_part()) {
        return openmoo2::Unexpected{std::string{"the processor lacks AES, PCLMUL or AVX, or libsodium does not start"}};
    }
    return below_.listen();
}
void WordHost::stop_listening() {
    visitors_.clear();
    below_.stop_listening();
}
std::unique_ptr<Connection> WordHost::connect(const std::string&) {
    return nullptr;
}

// ---- the guest ----

class WordGuest::Watched final : public Connection {
public:
    Watched(std::unique_ptr<ProvenConnection> line, std::shared_ptr<Told> told)
        : line_(std::move(line)), told_(std::move(told)) {
        told_->line = this;
    }
    ~Watched() override {
        close();
        if (told_->line == this) {
            told_->line = nullptr;
        }
    }
    Watched(const Watched&) = delete;
    Watched& operator=(const Watched&) = delete;
    void send(std::span<const std::uint8_t> packet) override { line_->send(packet); }
    std::optional<std::vector<std::uint8_t>> receive() override {
        auto out = line_->receive();
        look();
        return out;
    }
    std::size_t largest_packet() const noexcept override { return line_->largest_packet(); }
    bool open() const noexcept override { return line_->open(); }
    void close() override {
        line_->close();
        look();
    }

private:
    void look() {
        if (told_->line != this) {
            return;  // a newer line speaks now
        }
        told_->why = line_->why();
        if (line_->proven() && line_->used().word() && told_->known && told_->known->same(line_->used())) {
            told_->known = line_->follows();
        }
    }
    std::unique_ptr<ProvenConnection> line_;
    std::shared_ptr<Told> told_;
};

WordGuest::WordGuest(openmoo2::net::Connector& below, ProvenConnection::Clock clock, ProvenConnection::Grow grow)
    : below_(below), clock_(std::move(clock)), grow_(std::move(grow)) {}

bool WordGuest::try_again() {
    if (!secret()) {
        return false;
    }
    const Known mine = *told_->known;
    start_with(mine);  // the line that was refused has no say any more
    return true;
}
bool WordGuest::use(std::string_view typed) {
    const auto known = known_from_word(typed);
    if (known) {
        start_with(*known);
    }
    return known.has_value();
}
bool WordGuest::use(const Known& secret) {
    if (!secret.seat_secret()) {
        return false;
    }
    start_with(secret);
    return true;
}
void WordGuest::start_with(const Known& known) {
    if (told_->line != nullptr) {
        told_->line->close();
    }
    told_ = std::make_shared<Told>();  // an older line has no say any more
    told_->known = known;
}
std::optional<Known> WordGuest::secret() const {
    return told_->known && !told_->known->word() ? told_->known : std::nullopt;
}

std::unique_ptr<Connection> WordGuest::connect(const std::string& place) {
    if (told_->line != nullptr) {  // first: it may just be waiting for the answer to his proof, and that counts
        told_->line->close();
    }
    if (!told_->known || told_->why == End::wrong_word || told_->why == End::other_version || !can_take_part()) {
        return nullptr;
    }
    auto line = below_.connect(place);
    if (!line) {
        return nullptr;
    }
    told_->why = End::no;
    auto proven = std::make_unique<ProvenConnection>(std::move(line), *told_->known, clock_, grow_);
    return std::make_unique<Watched>(std::move(proven), told_);
}
openmoo2::Expected<std::string, std::string> WordGuest::listen() {
    return openmoo2::Unexpected{std::string{"a guest does not listen"}};
}

}  // namespace trial
