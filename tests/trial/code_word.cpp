// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "code_word.hpp"

#include <sodium.h>

#include <algorithm>
#include <cstdlib>

namespace trial {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::string_view kName = "CPaceRistretto255";  // the draft's name for this set of functions
constexpr std::string_view kCaller = "openmoo2 guest", kCalled = "openmoo2 host";
constexpr std::size_t kHashBlock = 128;  // of SHA-512
constexpr std::size_t kMostWaiting = 64;
constexpr std::size_t kSealed = 1 + 8 + crypto_aead_xchacha20poly1305_ietf_ABYTES;  // kind, count, mark

// The packets in their order: the caller begins, and he proves himself first, so the host sees every wrong try.
enum Kind : std::uint8_t { kFirst = 1, kSecond, kCallerProof, kCalledProof, kData };

// Starts libsodium; without it nothing here may run.
void ready() {
    if (sodium_init() < 0) {
        std::abort();
    }
}

void add(Bytes& out, Data data) {
    out.insert(out.end(), data.begin(), data.end());
}
// The length in front, seven bits in a byte.
void add_with_length(Bytes& out, Data data) {
    std::size_t size = data.size();
    while (size >= 128) {
        out.push_back(static_cast<std::uint8_t>(size % 128 + 128));
        size /= 128;
    }
    out.push_back(static_cast<std::uint8_t>(size));
    add(out, data);
}
Hash hash_of(const Bytes& data) {
    Hash out{};
    crypto_hash_sha512(out.data(), data.data(), data.size());
    return out;
}
Hash mark_of(Data key, const Bytes& data) {
    Hash out{};
    crypto_auth_hmacsha512_state state;
    crypto_auth_hmacsha512_init(&state, key.data(), key.size());
    crypto_auth_hmacsha512_update(&state, data.data(), data.size());
    crypto_auth_hmacsha512_final(&state, out.data());
    return out;
}
std::array<std::uint8_t, crypto_aead_xchacha20poly1305_ietf_NPUBBYTES> nonce_of(std::uint64_t count) {
    std::array<std::uint8_t, crypto_aead_xchacha20poly1305_ietf_NPUBBYTES> out{};
    for (std::size_t n = 0; n < 8; ++n) {
        out[n] = static_cast<std::uint8_t>(count >> (8 * n));
    }
    return out;
}

}  // namespace

Data data_of(std::string_view text) noexcept {
    return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()};
}

std::string word_of(std::string_view typed) {
    std::string out;
    for (const char c : typed) {
        if (c >= 'a' && c <= 'z') {
            out.push_back(static_cast<char>(c - 'a' + 'A'));
        } else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            out.push_back(c);
        }
    }
    return out;
}

// ---- CPace, sections 7 and 8.3 of the draft ----

Point cpace_generator(Data word, Data channel, Data session) {
    ready();
    Bytes text;
    add_with_length(text, data_of(kName));
    add_with_length(text, word);
    const std::size_t used = text.size() + 1;
    const Bytes zeros(used < kHashBlock ? kHashBlock - used : 0, 0);  // fills the first block of the hash
    add_with_length(text, zeros);
    add_with_length(text, channel);
    add_with_length(text, session);
    const Hash hash = hash_of(text);
    Point out{};
    crypto_core_ristretto255_from_hash(out.data(), hash.data());
    return out;
}

std::optional<Point> cpace_multiply(const Scalar& secret, const Point& point) {
    ready();
    Point out{};
    if (crypto_scalarmult_ristretto255(out.data(), secret.data(), point.data()) != 0) {
        return std::nullopt;
    }
    return out;
}

Hash cpace_key(Data session, const Point& common, const Share& caller, const Share& called) {
    Bytes text;
    add_with_length(text, data_of(std::string{kName} + "_ISK"));
    add_with_length(text, session);
    add_with_length(text, common);
    for (const Share* share : {&caller, &called}) {
        add_with_length(text, share->point);
        add_with_length(text, data_of(share->who));
    }
    return hash_of(text);
}

// ---- the connection ----

ProvenConnection::ProvenConnection(std::unique_ptr<openmoo2::net::Connection> line, std::string_view word, Side side)
    : line_(std::move(line)), word_(word_of(word)), side_(side) {
    ready();
    if (!line_ || word_.empty()) {
        wrong_ = true;
        return;
    }
    crypto_core_ristretto255_scalar_random(secret_.data());
    if (side_ == Side::is_called) {
        next_step_ = kFirst;
        return;
    }
    randombytes_buf(session_.data(), session_.size());
    const auto own = cpace_multiply(secret_, cpace_generator(data_of(word_), {}, session_));
    if (!own) {
        fail();
        return;
    }
    own_ = *own;
    Packet out{kFirst};
    add(out, session_);
    add(out, own_);
    line_->send(out);
    next_step_ = kSecond;
}

void ProvenConnection::fail() {
    wrong_ = true;
    waiting_.clear();
    line_->close();
}

// Both have the common point: the keys for each direction, and what each side has to show.
void ProvenConnection::agree(const Point& caller, const Point& called, const Point& common) {
    const Share a{.point = caller, .who = std::string{kCaller}}, b{.point = called, .who = std::string{kCalled}};
    const Hash key = cpace_key(session_, common, a, b);
    Bytes for_marks;
    add(for_marks, data_of("CPaceMac"));
    add(for_marks, session_);
    add(for_marks, key);
    const Hash mark_key = hash_of(for_marks);
    const auto proof = [&mark_key](const Share& share) {
        Bytes said;
        add_with_length(said, share.point);
        add_with_length(said, data_of(share.who));
        return mark_of(mark_key, said);
    };
    const auto direction = [&key](std::string_view name) {
        const Hash whole = mark_of(key, Bytes(data_of(name).begin(), data_of(name).end()));
        std::array<std::uint8_t, 32> out{};
        std::copy_n(whole.begin(), out.size(), out.begin());
        return out;
    };
    const bool calls = side_ == Side::calls;
    own_proof_ = proof(calls ? a : b);
    his_proof_ = proof(calls ? b : a);
    key_out_ = direction(calls ? "openmoo2 guest to host" : "openmoo2 host to guest");
    key_in_ = direction(calls ? "openmoo2 host to guest" : "openmoo2 guest to host");
    sodium_memzero(secret_.data(), secret_.size());
}

bool ProvenConnection::take(const Packet& packet) {
    if (packet.empty() || packet[0] != next_step_) {
        return false;
    }
    const Data body = Data{packet}.subspan(1);
    const auto say = [this](Kind kind, Data data) {
        Packet out{kind};
        add(out, data);
        line_->send(out);
    };
    Point his{};
    switch (next_step_) {
        case kFirst: {
            if (body.size() != session_.size() + his.size()) {
                return false;
            }
            std::copy_n(body.begin(), session_.size(), session_.begin());
            std::copy_n(body.begin() + static_cast<std::ptrdiff_t>(session_.size()), his.size(), his.begin());
            const auto own = cpace_multiply(secret_, cpace_generator(data_of(word_), {}, session_));
            const auto common = cpace_multiply(secret_, his);
            if (!own || !common) {
                return false;
            }
            own_ = *own;
            agree(his, own_, *common);
            say(kSecond, own_);
            next_step_ = kCallerProof;
            return true;
        }
        case kSecond: {
            if (body.size() != his.size()) {
                return false;
            }
            std::copy_n(body.begin(), his.size(), his.begin());
            const auto common = cpace_multiply(secret_, his);
            if (!common) {
                return false;
            }
            agree(own_, his, *common);
            say(kCallerProof, own_proof_);
            next_step_ = kCalledProof;
            return true;
        }
        default:  // the proof of the other one
            if (body.size() != his_proof_.size() ||
                sodium_memcmp(body.data(), his_proof_.data(), his_proof_.size()) != 0) {
                return false;
            }
            if (side_ == Side::is_called) {
                say(kCalledProof, own_proof_);
            }
            proven_ = true;
            for (const Packet& packet_before : std::exchange(waiting_, {})) {
                seal(packet_before);
            }
            return true;
    }
}

void ProvenConnection::seal(std::span<const std::uint8_t> packet) {
    const std::uint64_t count = ++sent_;
    const auto nonce = nonce_of(count);
    Packet out(packet.size() + kSealed);
    out[0] = kData;
    std::copy_n(nonce.begin(), 8, out.begin() + 1);
    crypto_aead_xchacha20poly1305_ietf_encrypt(out.data() + 9, nullptr, packet.data(), packet.size(), out.data(), 9,
                                               nullptr, nonce.data(), key_out_.data());
    line_->send(out);
}

void ProvenConnection::send(std::span<const std::uint8_t> packet) {
    if (wrong_ || packet.size() > largest_packet()) {
        return;
    }
    if (proven_) {
        seal(packet);
    } else if (waiting_.size() < kMostWaiting) {
        waiting_.emplace_back(packet.begin(), packet.end());
    } else {
        fail();
    }
}

std::optional<std::vector<std::uint8_t>> ProvenConnection::receive() {
    while (!wrong_) {
        const auto packet = line_->receive();
        if (!packet) {
            return std::nullopt;
        }
        if (!proven_) {
            if (!take(*packet)) {
                fail();
            }
            continue;
        }
        const auto nonce = nonce_of(received_ + 1);
        if (packet->size() < kSealed || (*packet)[0] != kData ||
            !std::equal(nonce.begin(), nonce.begin() + 8, packet->begin() + 1)) {
            fail();
            break;
        }
        std::vector<std::uint8_t> out(packet->size() - kSealed);
        if (crypto_aead_xchacha20poly1305_ietf_decrypt(out.data(), nullptr, nullptr, packet->data() + 9,
                                                       packet->size() - 9, packet->data(), 9, nonce.data(),
                                                       key_in_.data()) != 0) {
            fail();
            break;
        }
        ++received_;
        return out;
    }
    return std::nullopt;
}

std::size_t ProvenConnection::largest_packet() const noexcept {
    return line_ ? line_->largest_packet() - kSealed : 0;
}
bool ProvenConnection::open() const noexcept {
    return !wrong_ && line_->open();
}
void ProvenConnection::close() {
    if (line_) {
        line_->close();
    }
}

}  // namespace trial
