// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "code_word.hpp"

#include <algorithm>
#include <utility>

namespace openmoo2::net {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::string_view kSuite = "CPaceRistretto255";  // the draft's name for this set of functions
constexpr std::string_view kSuiteKey = "CPaceRistretto255_ISK";
constexpr std::string_view kCaller = "openmoo2 guest", kCalled = "openmoo2 host";
constexpr std::string_view kChannel = "openmoo2 code word";
constexpr std::size_t kHashBlock = 128;  // of SHA-512
constexpr std::size_t kMostWaiting = 64;
constexpr std::size_t kHalfSession = 16;
constexpr std::size_t kStreamHead = crypto_secretstream_xchacha20poly1305_HEADERBYTES;
constexpr std::size_t kSealed = 1 + crypto_secretstream_xchacha20poly1305_ABYTES;  // more than the packet itself

// The packets in their order. The first bytes of kNo, kGreeting and kFirst (kind, then reason and version, or version)
// never change, so programs of all versions can tell each other what is wrong. The caller proves himself first, so the
// one who is called sees every wrong try.
enum Kind : std::uint8_t {
    kNo,           // reason, version
    kGreeting,     // version, half of the session's name
    kFirst,        // version, name of what he knows, the other half, point
    kSecond,       // point
    kCallerProof,  // proof
    kCalledProof,  // proof, head of the stream
    kGot,          // head of the stream, nothing sealed
    kData,         // a sealed packet
};

// A text that holds something secret. It never grows: a vector that moves leaves its old bytes behind.
class SecretText {
public:
    SecretText() { bytes_.reserve(kMost); }
    ~SecretText() { sodium_memzero(bytes_.data(), bytes_.size()); }
    SecretText(const SecretText&) = delete;
    SecretText& operator=(const SecretText&) = delete;
    void add(Data data) { bytes_.insert(bytes_.end(), data.begin(), data.end()); }
    // The length in front, seven bits in a byte.
    void add_with_length(Data data) {
        std::size_t size = data.size();
        for (; size >= 128; size /= 128) {
            bytes_.push_back(static_cast<std::uint8_t>(size % 128 + 128));
        }
        bytes_.push_back(static_cast<std::uint8_t>(size));
        add(data);
    }
    [[nodiscard]] Data data() const noexcept { return bytes_; }

private:
    static constexpr std::size_t kMost = 1024;  // all texts here are far below it
    Bytes bytes_{};
};

void hash_of(Hash& out, Data data) {
    crypto_hash_sha512(out.data(), data.data(), data.size());
}
void mark_of(Hash& out, Data key, Data data) {
    Secret<crypto_auth_hmacsha512_state> state;
    crypto_auth_hmacsha512_init(&state.value, key.data(), key.size());
    crypto_auth_hmacsha512_update(&state.value, data.data(), data.size());
    crypto_auth_hmacsha512_final(&state.value, out.data());
}
// The first bytes of the mark of a name: a value of its own for each purpose.
template <std::size_t N>
void derive(std::array<std::uint8_t, N>& out, Data key, std::string_view purpose) {
    Secret<Hash> whole;
    mark_of(whole.value, key, data_of(purpose));
    std::copy_n(whole.value.begin(), N, out.begin());
}
// Takes N bytes from the front; they are there.
template <std::size_t N>
std::array<std::uint8_t, N> cut_off(Data& data) {
    std::array<std::uint8_t, N> out{};
    std::copy_n(data.begin(), N, out.begin());
    data = data.subspan(N);
    return out;
}

}  // namespace

void wipe(void* bytes, std::size_t size) noexcept {
    sodium_memzero(bytes, size);
}

Data data_of(std::string_view text) noexcept {
    return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

bool can_take_part() {
    return sodium_init() >= 0 && crypto_aead_aes256gcm_is_available() == 1;
}

// ---- CPace, sections 7 and 8.3 of the draft ----

void cpace_generator(Point& out, Data word, Data channel, Data session) {
    SecretText text;
    text.add_with_length(data_of(kSuite));
    text.add_with_length(word);
    const std::size_t used = text.data().size() + 1;
    const Bytes zeros(used < kHashBlock ? kHashBlock - used : 0, 0);  // fills the first block of the hash
    text.add_with_length(zeros);
    text.add_with_length(channel);
    text.add_with_length(session);
    Secret<Hash> hash;
    hash_of(hash.value, text.data());
    crypto_core_ristretto255_from_hash(out.data(), hash.value.data());
}

bool cpace_multiply(Point& out, const Scalar& secret, const Point& point) {
    return crypto_scalarmult_ristretto255(out.data(), secret.data(), point.data()) == 0;
}

void cpace_key(Hash& out, Data session, const Point& common, const Share& caller, const Share& called) {
    SecretText text;
    text.add_with_length(data_of(kSuiteKey));
    text.add_with_length(session);
    text.add_with_length(common);
    text.add_with_length(caller.point);
    text.add_with_length(data_of(caller.who));
    text.add_with_length(called.point);
    text.add_with_length(data_of(called.who));
    hash_of(out, text.data());
}

// ---- words ----

bool Known::same(const Known& other) const noexcept {
    return size == other.size && size > 0 && name == other.name &&
           sodium_memcmp(secret.value.data(), other.secret.value.data(), size) == 0;
}

bool Known::seat_secret() const noexcept {
    return size == secret.value.size() && sodium_is_zero(secret.value.data(), size) == 0 && !names_word(name);
}

bool names_word(const KnownName& name) noexcept {
    return sodium_is_zero(name.data() + 1, name.size() - 1) == 1;
}

std::string make_word(std::string_view taken) {
    std::string out;
    while (out.size() < kWordLetters) {
        const char next = kLetters[randombytes_uniform(static_cast<std::uint32_t>(kLetters.size()))];
        if (!out.empty() || taken.find(next) == std::string_view::npos) {
            out.push_back(next);
        }
    }
    return out;
}

std::optional<Known> known_from_word(std::string_view typed) {
    Known out;
    for (char c : typed) {
        if (c == ' ' || c == '-') {
            continue;
        }
        c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
        if (kLetters.find(c) == std::string_view::npos || out.size == kWordLetters) {
            return std::nullopt;
        }
        out.secret.value[out.size] = static_cast<std::uint8_t>(c);
        ++out.size;
    }
    if (out.size != kWordLetters) {
        return std::nullopt;
    }
    out.name[0] = out.secret.value[0];
    return out;
}

// ---- the connection: both sides ----

ProvenConnection::ProvenConnection(Line line, const Known& known, LineClock clock, LineGrows grow)
    : line_(std::move(line)), clock_(std::move(clock)), grow_(std::move(grow)), calls_(true), known_(known) {
    begun_ = clock_();
    due_ = kGreeting;
    if (sodium_init() < 0 || known_.size == 0) {
        end(WordEnd::broken);
    }
}

ProvenConnection::ProvenConnection(Line line, Find find, LineClock clock, LineGrows grow)
    : line_(std::move(line)), clock_(std::move(clock)), find_(std::move(find)), grow_(std::move(grow)), calls_(false) {
    begun_ = clock_();
    due_ = kFirst;
    if (sodium_init() < 0) {
        end(WordEnd::broken);
        return;
    }
    randombytes_buf(session_.data(), kHalfSession);
    const std::array<std::uint8_t, 1> version{kWordVersion};
    say(kGreeting, {version, Data{session_}.first(kHalfSession)});
}

void ProvenConnection::end(WordEnd why) {
    if (end_ == WordEnd::no) {
        // The other one has seen the proof of the word. That was one guess for him, whatever he sends instead of his
        // own proof and whoever closes the line: the person decides about another try, no program.
        const bool guessed = calls_ && !proven_ && due_ == kCalledProof && known_.word();
        end_ = guessed ? WordEnd::wrong_word : why;
        waiting_.clear();
        line_->close();
    }
}

void ProvenConnection::refuse(WordEnd why) {
    if (end_ == WordEnd::no) {
        const std::array<std::uint8_t, 2> reason{static_cast<std::uint8_t>(why), kWordVersion};
        say(kNo, {reason});
        end(why);
    }
}

void ProvenConnection::say(std::uint8_t kind, std::initializer_list<Data> parts) {
    Packet out{kind};
    for (const Data part : parts) {
        out.insert(out.end(), part.begin(), part.end());
    }
    line_->send(out);
}

// The own point. The name of the session is whole by then.
bool ProvenConnection::make_own() {
    crypto_core_ristretto255_scalar_random(own_secret_.value.data());
    Bytes channel(kChannel.begin(), kChannel.end());
    channel.push_back(kWordVersion);
    channel.insert(channel.end(), known_.name.begin(), known_.name.end());
    Secret<Point> generator;
    cpace_generator(generator.value, known_.data(), channel, session_);
    return cpace_multiply(own_, own_secret_.value, generator.value);
}

// The common key, and from it: what each side has to show, a key for each direction, the secret of the seat.
bool ProvenConnection::agree(const Point& his) {
    Secret<Point> common;
    if (!cpace_multiply(common.value, own_secret_.value, his)) {
        return false;
    }
    sodium_memzero(own_secret_.value.data(), own_secret_.value.size());
    const Share caller{.point = calls_ ? own_ : his, .who = kCaller};
    const Share called{.point = calls_ ? his : own_, .who = kCalled};
    Secret<Hash> key;
    cpace_key(key.value, session_, common.value, caller, called);
    SecretText for_marks;
    for_marks.add(data_of("CPaceMac"));
    for_marks.add(session_);
    for_marks.add(key.value);
    Secret<Hash> mark_key;
    hash_of(mark_key.value, for_marks.data());
    const auto proof = [&mark_key](Hash& out, const Share& share) {
        SecretText said;
        said.add_with_length(share.point);
        said.add_with_length(data_of(share.who));
        mark_of(out, mark_key.value, said.data());
    };
    proof(calls_ ? own_proof_ : his_proof_, caller);
    proof(calls_ ? his_proof_ : own_proof_, called);
    derive(calls_ ? key_out_.value : key_in_.value, key.value, "openmoo2 guest to host");
    derive(calls_ ? key_in_.value : key_out_.value, key.value, "openmoo2 host to guest");
    if (known_.word()) {
        derive(follows_.name, key.value, "openmoo2 name of the seat");
        derive(follows_.secret.value, key.value, "openmoo2 secret of the seat");
        follows_.size = follows_.secret.value.size();
    }
    return true;
}

// ---- the proof ----

void ProvenConnection::work() {
    while (end_ == WordEnd::no && !proven_) {
        const auto packet = line_->receive();
        if (!packet) {
            break;
        }
        take(*packet);
    }
    if (end_ != WordEnd::no || proven_) {
        return;
    }
    const Millis most = due_ == kGreeting ? kAnswerTime : due_ == kFirst ? kFirstTime : kProofTime;
    const bool late = clock_() - begun_ > most;
    if (late || !line_->open()) {
        end(late ? WordEnd::silent : WordEnd::cut);
    }
}

void ProvenConnection::take(Data packet) {
    if (packet.empty() || packet.size() > kLargestProof) {
        end(WordEnd::broken);
        return;
    }
    const Data body = packet.subspan(1);
    if (packet[0] == kNo && calls_ && body.size() >= 2) {
        const bool a_reason = body[0] > 0 && body[0] <= static_cast<std::uint8_t>(kLastWordEnd);
        end(a_reason ? static_cast<WordEnd>(body[0]) : WordEnd::cut);
        return;
    }
    if (packet[0] != due_) {
        end(WordEnd::broken);
        return;
    }
    switch (due_) {
        case kGreeting:
            take_greeting(body);
            break;
        case kFirst:
            take_first(body);
            break;
        case kSecond:
            take_second(body);
            break;
        case kCallerProof:
            take_caller_proof(body);
            break;
        case kCalledProof:
            take_called_proof(body);
            break;
        default:
            take_got(body);
            break;
    }
}

void ProvenConnection::take_greeting(Data body) {
    if (body.empty() || body[0] != kWordVersion) {
        end(body.empty() ? WordEnd::broken : WordEnd::other_version);
        return;
    }
    if (body.size() != 1 + kHalfSession) {
        end(WordEnd::broken);
        return;
    }
    std::copy_n(body.begin() + 1, kHalfSession, session_.begin());
    randombytes_buf(session_.data() + kHalfSession, kHalfSession);
    if (!make_own()) {
        end(WordEnd::broken);
        return;
    }
    const std::array<std::uint8_t, 1> version{kWordVersion};
    say(kFirst, {version, known_.name, Data{session_}.subspan(kHalfSession), own_});
    due_ = kSecond;
    begun_ = clock_();
}

void ProvenConnection::take_first(Data body) {
    if (body.empty()) {
        end(WordEnd::broken);
        return;
    }
    if (body[0] != kWordVersion) {
        refuse(WordEnd::other_version);
        return;
    }
    if (body.size() != 1 + sizeof(KnownName) + kHalfSession + sizeof(Point)) {
        end(WordEnd::broken);
        return;
    }
    body = body.subspan(1);
    const KnownName name = cut_off<sizeof(KnownName)>(body);
    const auto half = cut_off<kHalfSession>(body);
    std::ranges::copy(half, session_.begin() + kHalfSession);
    const Point his = cut_off<sizeof(Point)>(body);
    const auto known = find_(name);
    if (end_ != WordEnd::no) {
        return;  // refused
    }
    if (known) {
        known_ = *known;
    } else {  // nobody learns that there is none: it goes on with a random word, the same steps, and comes to a wrong
              // one
        found_ = false;
        known_.name = name;
        known_.size = kWordLetters;
        randombytes_buf(known_.secret.value.data(), known_.size);
    }
    if (!make_own() || !agree(his)) {
        end(WordEnd::broken);
        return;
    }
    say(kSecond, {own_});
    due_ = kCallerProof;
}

void ProvenConnection::take_second(Data body) {
    if (body.size() != sizeof(Point) || !agree(cut_off<sizeof(Point)>(body))) {
        end(WordEnd::broken);
        return;
    }
    say(kCallerProof, {own_proof_});
    due_ = kCalledProof;
}

void ProvenConnection::take_caller_proof(Data body) {
    // It may be gone meanwhile: used by somebody else, taken back, or guessed at too often.
    const auto still = find_(known_.name);
    if (end_ != WordEnd::no) {
        return;  // refused
    }
    if (body.size() != his_proof_.size() || !found_ || !still || !still->same(known_) ||
        sodium_memcmp(body.data(), his_proof_.data(), his_proof_.size()) != 0) {
        refuse(WordEnd::wrong_word);
        return;
    }
    agreed_ = true;
    if (grow_) {
        grow_(*line_);
    }
    std::array<std::uint8_t, kStreamHead> head{};
    crypto_secretstream_xchacha20poly1305_init_push(&out_.value, head.data(), key_out_.value.data());
    say(kCalledProof, {own_proof_, head});
    due_ = kGot;
}

void ProvenConnection::take_called_proof(Data body) {
    if (body.size() != his_proof_.size() + kStreamHead ||
        sodium_memcmp(body.data(), his_proof_.data(), his_proof_.size()) != 0 ||
        crypto_secretstream_xchacha20poly1305_init_pull(&in_.value, body.data() + his_proof_.size(),
                                                        key_in_.value.data()) != 0) {
        end(WordEnd::wrong_word);
        return;
    }
    if (grow_) {
        grow_(*line_);
    }
    agreed_ = true;
    proven_ = true;
    std::array<std::uint8_t, kStreamHead> head{};
    crypto_secretstream_xchacha20poly1305_init_push(&out_.value, head.data(), key_out_.value.data());
    const Packet nothing = sealed(kGot, {});
    say(kGot, {head, Data{nothing}.subspan(1)});
    send_waiting();
}

void ProvenConnection::take_got(Data body) {
    if (body.size() != kStreamHead + kSealed - 1 ||
        crypto_secretstream_xchacha20poly1305_init_pull(&in_.value, body.data(), key_in_.value.data()) != 0 ||
        !opened(body.subspan(kStreamHead))) {
        end(WordEnd::broken);
        return;
    }
    proven_ = true;
    send_waiting();
}

void ProvenConnection::send_waiting() {
    for (const Packet& packet : std::exchange(waiting_, {})) {
        line_->send(sealed(kData, packet));
    }
}

// ---- packets after it ----

// The stream counts by itself: a packet that comes twice, late or out of its order cannot be opened.
ProvenConnection::Packet ProvenConnection::sealed(std::uint8_t kind, Data packet) {
    Packet out(packet.size() + kSealed);
    out[0] = kind;
    crypto_secretstream_xchacha20poly1305_push(&out_.value, out.data() + 1, nullptr, packet.data(), packet.size(),
                                               nullptr, 0, crypto_secretstream_xchacha20poly1305_TAG_MESSAGE);
    return out;
}

std::optional<ProvenConnection::Packet> ProvenConnection::opened(Data packet) {
    if (packet.size() < kSealed - 1) {
        return std::nullopt;
    }
    Packet out(packet.size() - (kSealed - 1));
    unsigned char tag = 0;
    if (crypto_secretstream_xchacha20poly1305_pull(&in_.value, out.data(), nullptr, &tag, packet.data(), packet.size(),
                                                   nullptr, 0) != 0) {
        return std::nullopt;
    }
    return out;
}

void ProvenConnection::send(std::span<const std::uint8_t> packet) {
    if (end_ != WordEnd::no || packet.size() > largest_packet()) {
        return;
    }
    if (proven_) {
        line_->send(sealed(kData, packet));
    } else if (waiting_.size() < kMostWaiting) {
        waiting_.emplace_back(packet.begin(), packet.end());
    } else {
        end(WordEnd::broken);
    }
}

std::optional<std::vector<std::uint8_t>> ProvenConnection::receive() {
    work();
    if (end_ != WordEnd::no || !proven_) {
        return std::nullopt;
    }
    const auto packet = line_->receive();
    if (!packet) {
        return std::nullopt;
    }
    std::optional<Packet> out;
    if (!packet->empty() && packet->front() == kData) {
        out = opened(Data{*packet}.subspan(1));
    }
    if (!out) {
        end(WordEnd::broken);
    }
    return out;
}

std::size_t ProvenConnection::largest_packet() const noexcept {
    const std::size_t below = line_->largest_packet();
    return below > kSealed ? below - kSealed : 0;
}
bool ProvenConnection::open() const noexcept {
    return end_ == WordEnd::no && line_->open();
}
void ProvenConnection::close() {
    end(WordEnd::cut);
}

}  // namespace openmoo2::net
