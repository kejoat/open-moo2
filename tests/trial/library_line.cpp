// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "library_line.hpp"

#include <steam/isteamnetworkingutils.h>
#include <steam/steamnetworkingsockets.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <deque>
#include <map>
#include <span>
#include <thread>
#include <utility>
#include <vector>

namespace trial {
namespace {

using openmoo2::net::Connection;

// Channel cuts its messages to this size; the library cuts them again to what a network carries.
constexpr std::size_t kPacket = std::size_t{32} << 10U;
constexpr int kMostAtTheDoor = 64;  // that nobody has accepted yet
constexpr int kBuffer = 4 << 20;    // bytes that wait here to be sent
constexpr int kRate = 1 << 20;      // bytes in a second: the library measures nothing, it sends at the rate it is told
constexpr int kSilence = 15000;     // ms, as Channel::kSilentAfter

constexpr std::size_t kMostLeaving = 64;                       // closed lines that still send
constexpr SteamNetworkingMicroseconds kLastWords = 3'000'000;  // for so long

bool library_runs = false;

}  // namespace

// An open port. The library ends every connection that came through a port when that is closed, so it stays open until
// the last of them is gone; whoever comes after stop_listening() is sent away.
struct Door : std::enable_shared_from_this<Door> {
    Door(HSteamListenSocket s, const LibraryWay& w) : socket(s), way(w) { all()[s] = this; }
    ~Door() {
        all().erase(socket);
        if (library_runs) {
            SteamNetworkingSockets()->CloseListenSocket(socket);
        }
    }
    Door(const Door&) = delete;
    Door& operator=(const Door&) = delete;
    static std::map<HSteamListenSocket, Door*>& all() {
        static std::map<HSteamListenSocket, Door*> doors;
        return doors;
    }
    HSteamListenSocket socket;
    LibraryWay way;
    bool takes_new = true;
    std::deque<HSteamNetConnection> waiting{};
};

namespace {

// Called by RunCallbacks() in our own thread: somebody has come.
void changed(SteamNetConnectionStatusChangedCallback_t* news) {
    if (news->m_eOldState != k_ESteamNetworkingConnectionState_None ||
        news->m_info.m_eState != k_ESteamNetworkingConnectionState_Connecting) {
        return;
    }
    const auto door = Door::all().find(news->m_info.m_hListenSocket);
    if (door == Door::all().end()) {
        return;  // a connection of our own
    }
    if (!door->second->takes_new || door->second->waiting.size() >= kMostAtTheDoor) {
        SteamNetworkingSockets()->CloseConnection(news->m_hConn, 0, "full", false);
        return;
    }
    door->second->waiting.push_back(news->m_hConn);
}

// A closed line with something left to send. The library's own way of doing that has no end: whoever never confirms a
// packet but goes on sending could keep thousands of them alive, and then nobody else gets in.
struct Leaving {
    HSteamNetConnection line = k_HSteamNetConnection_Invalid;
    SteamNetworkingMicroseconds until = 0;
    std::shared_ptr<Door> door{};  // the port stays open for it
    bool known = false;            // no stranger's
};
std::vector<Leaving>& leaving_lines() {
    static std::vector<Leaving> all;
    return all;
}
bool has_left(const Leaving& l) {
    SteamNetConnectionRealTimeStatus_t now;
    const bool stands =
        SteamNetworkingSockets()->GetConnectionRealTimeStatus(l.line, &now, 0, nullptr) == k_EResultOK &&
        (now.m_eState == k_ESteamNetworkingConnectionState_Connecting ||
         now.m_eState == k_ESteamNetworkingConnectionState_FindingRoute ||
         now.m_eState == k_ESteamNetworkingConnectionState_Connected);
    if (stands && now.m_cbPendingReliable + now.m_cbSentUnackedReliable > 0 &&
        SteamNetworkingUtils()->GetLocalTimestamp() < l.until) {
        return false;
    }
    SteamNetworkingSockets()->CloseConnection(l.line, 0, nullptr, false);
    return true;
}
void let_leave(HSteamNetConnection line, std::shared_ptr<Door> door, bool known) {
    auto& all = leaving_lines();
    if (all.size() >= kMostLeaving) {
        // Many strangers who are sent away must not take a goodbye with them.
        const auto stranger = std::ranges::find(all, false, &Leaving::known);
        const auto goes = stranger != all.end() ? stranger : all.begin();
        SteamNetworkingSockets()->CloseConnection(goes->line, 0, nullptr, false);
        all.erase(goes);
    }
    all.push_back({.line = line,
                   .until = SteamNetworkingUtils()->GetLocalTimestamp() + kLastWords,
                   .door = std::move(door),
                   .known = known});
}

std::vector<SteamNetworkingConfigValue_t> settings(int first_packets) {
    std::vector<SteamNetworkingConfigValue_t> out;
    const auto number = [&out](ESteamNetworkingConfigValue what, int value) {
        out.emplace_back().SetInt32(what, value);
    };
    number(k_ESteamNetworkingConfig_Unencrypted, 0);  // never without encryption (S53)
    number(k_ESteamNetworkingConfig_TimeoutInitial, kSilence);
    number(k_ESteamNetworkingConfig_TimeoutConnected, kSilence);
    number(k_ESteamNetworkingConfig_SendBufferSize, kBuffer);
    number(k_ESteamNetworkingConfig_RecvMaxMessageSize, first_packets > 0 ? first_packets : static_cast<int>(kPacket));
    number(k_ESteamNetworkingConfig_SendRateMin, kRate);
    number(k_ESteamNetworkingConfig_SendRateMax, kRate);
    out.emplace_back().SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged,
                              reinterpret_cast<void*>(&changed));
    return out;
}

class LibraryConnection final : public Connection {
public:
    LibraryConnection(HSteamNetConnection line, int cut_after, std::shared_ptr<Door> door = {})
        : line_(line), cut_after_(cut_after), door_(std::move(door)) {}
    ~LibraryConnection() override { close(); }

    void send(std::span<const std::uint8_t> packet) override {
        if (closed_ || packet.size() > kPacket) {
            return;
        }
        if (cut_after_ > 0 && ++sent_ > cut_after_) {
            SteamNetworkingSockets()->CloseConnection(line_, 0, "cut", false);
            closed_ = true;
            return;
        }
        const EResult went = SteamNetworkingSockets()->SendMessageToConnection(
            line_, packet.data(), static_cast<uint32>(packet.size()), k_nSteamNetworkingSend_ReliableNoNagle, nullptr);
        if (went == k_EResultLimitExceeded) {  // more than the buffer holds: this line does not get through
            close();
        }
    }
    std::optional<std::vector<std::uint8_t>> receive() override {
        look();
        return std::exchange(next_, std::nullopt);
    }
    std::size_t largest_packet() const noexcept override { return kPacket; }
    bool open() const noexcept override {
        if (closed_) {
            return false;
        }
        SteamNetConnectionInfo_t info;
        if (SteamNetworkingSockets()->GetConnectionInfo(line_, &info) &&
            (info.m_eState == k_ESteamNetworkingConnectionState_Connecting ||
             info.m_eState == k_ESteamNetworkingConnectionState_FindingRoute ||
             info.m_eState == k_ESteamNetworkingConnectionState_Connected)) {
            return true;
        }
        look();  // what came before the end can still be read
        return next_.has_value();
    }
    // Everything sent before still goes out (Library::look_after).
    void close() override {
        if (!closed_) {
            closed_ = true;
            if (library_runs) {
                let_leave(line_, std::move(door_), known_);
            }
        }
    }
    void take_large() {
        known_ = true;
        SteamNetworkingUtils()->SetConnectionConfigValueInt32(line_, k_ESteamNetworkingConfig_RecvMaxMessageSize,
                                                              static_cast<int>(kPacket));
    }
    [[nodiscard]] std::string address() const {
        SteamNetConnectionInfo_t info;
        if (closed_ || !SteamNetworkingSockets()->GetConnectionInfo(line_, &info)) {
            return {};
        }
        SteamNetworkingIPAddr from = info.m_addrRemote;
        from.m_port = 0;
        if (!from.IsIPv4()) {
            std::fill_n(from.m_ipv6 + 8, 8, uint8{0});
        }
        std::array<char, SteamNetworkingIPAddr::k_cchMaxString> text{};
        from.ToString(text.data(), text.size(), false);
        return text.data();
    }
    [[nodiscard]] std::optional<Facts> facts() const {
        SteamNetConnectionInfo_t info;
        if (closed_ || !SteamNetworkingSockets()->GetConnectionInfo(line_, &info) ||
            info.m_eState != k_ESteamNetworkingConnectionState_Connected) {
            return std::nullopt;
        }
        return Facts{.encrypted = (info.m_nFlags & k_nSteamNetworkConnectionInfoFlags_Unencrypted) == 0,
                     .knows_the_other = (info.m_nFlags & k_nSteamNetworkConnectionInfoFlags_Unauthenticated) == 0};
    }

private:
    void look() const {
        SteamNetworkingMessage_t* message = nullptr;
        if (closed_ || next_ || SteamNetworkingSockets()->ReceiveMessagesOnConnection(line_, &message, 1) != 1) {
            return;
        }
        const auto* data = static_cast<const std::uint8_t*>(message->m_pData);
        next_.emplace(data, data + message->m_cbSize);
        message->Release();
    }

    HSteamNetConnection line_;
    int cut_after_;
    std::shared_ptr<Door> door_;  // it came through
    int sent_ = 0;
    bool closed_ = false;
    bool known_ = false;  // has shown his proof
    mutable std::optional<std::vector<std::uint8_t>> next_{};
};

}  // namespace

Library::Library(const Weather& weather) {
    SteamNetworkingErrMsg error{};
    library_runs = GameNetworkingSockets_Init(nullptr, error);
    if (!library_runs) {
        std::fprintf(stderr, "the network library does not start: %s\n", error);
        return;
    }
    this->weather(weather);
}

void Library::weather(const Weather& weather) {
    ISteamNetworkingUtils& all = *SteamNetworkingUtils();
    all.SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketLoss_Send, weather.lost);
    all.SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketDup_Send, weather.twice);
    all.SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketReorder_Send, weather.mixed);
    all.SetGlobalConfigValueInt32(k_ESteamNetworkingConfig_FakePacketReorder_Time, weather.late);
    all.SetGlobalConfigValueInt32(k_ESteamNetworkingConfig_FakePacketLag_Send, weather.delay);
    if (weather.jitter > 0) {
        all.SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketJitter_Send_Avg, weather.jitter);
        all.SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketJitter_Send_Max, weather.jitter * 5);
        all.SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketJitter_Send_Pct, 100);
    }
}

Library::~Library() {
    if (!library_runs) {
        return;
    }
    while (leaving() > 0) {  // each of them has its end
        look_after();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    library_runs = false;
    GameNetworkingSockets_Kill();
}
void Library::look_after() {
    if (library_runs) {
        SteamNetworkingSockets()->RunCallbacks();
        std::erase_if(leaving_lines(), has_left);
    }
}
std::size_t Library::leaving() noexcept {
    return leaving_lines().size();
}
bool Library::started() noexcept {
    return library_runs;
}

LibraryConnector::LibraryConnector(LibraryWay way) : way_(way) {}
LibraryConnector::~LibraryConnector() {
    stop_listening();
}

openmoo2::Expected<std::string, std::string> LibraryConnector::listen() {
    const std::string place = "127.0.0.1:" + std::to_string(way_.port);
    if (door_) {
        return place;
    }
    // The port may still be open for those who came before stop_listening().
    for (const auto& [socket, door] : Door::all()) {
        if (door->way.port == way_.port && door->way.first_packets == way_.first_packets && !door->takes_new) {
            door->takes_new = true;
            door_ = door->shared_from_this();
            return place;
        }
    }
    SteamNetworkingIPAddr here;
    here.Clear();
    here.SetIPv4(0x7F000001, way_.port);
    const auto how = settings(way_.first_packets);
    const HSteamListenSocket socket =
        library_runs ? SteamNetworkingSockets()->CreateListenSocketIP(here, static_cast<int>(how.size()), how.data())
                     : k_HSteamListenSocket_Invalid;
    if (socket == k_HSteamListenSocket_Invalid) {
        return openmoo2::Unexpected{"nothing listens on " + place};
    }
    door_ = std::make_shared<Door>(socket, way_);
    return place;
}

void LibraryConnector::stop_listening() {
    if (!door_) {
        return;
    }
    door_->takes_new = false;
    for (const HSteamNetConnection line : std::exchange(door_->waiting, {})) {
        SteamNetworkingSockets()->CloseConnection(line, 0, nullptr, false);
    }
    door_.reset();
}

std::unique_ptr<Connection> LibraryConnector::accept() {
    Library::look_after();
    while (library_runs && door_ && !door_->waiting.empty()) {
        const HSteamNetConnection next = door_->waiting.front();
        door_->waiting.pop_front();
        if (SteamNetworkingSockets()->AcceptConnection(next) == k_EResultOK) {
            return std::make_unique<LibraryConnection>(next, way_.cut_after, door_);
        }
        SteamNetworkingSockets()->CloseConnection(next, 0, nullptr, false);  // gone again meanwhile
    }
    return nullptr;
}

std::unique_ptr<Connection> LibraryConnector::connect(const std::string& place) {
    SteamNetworkingIPAddr there;
    there.Clear();
    if (!library_runs || !there.ParseString(place.c_str()) || there.m_port == 0) {
        return nullptr;
    }
    Library::look_after();
    const auto how = settings(way_.first_packets);
    const HSteamNetConnection line =
        SteamNetworkingSockets()->ConnectByIPAddress(there, static_cast<int>(how.size()), how.data());
    return line == k_HSteamNetConnection_Invalid ? nullptr : std::make_unique<LibraryConnection>(line, way_.cut_after);
}

std::optional<Facts> facts_of(const Connection& line) {
    const auto* ours = dynamic_cast<const LibraryConnection*>(&line);
    return ours != nullptr ? ours->facts() : std::nullopt;
}

std::string address_of(const Connection& line) {
    const auto* ours = dynamic_cast<const LibraryConnection*>(&line);
    return ours != nullptr ? ours->address() : std::string{};
}
void take_large(Connection& line) {
    if (auto* ours = dynamic_cast<LibraryConnection*>(&line)) {
        ours->take_large();
    }
}

bool listens_with_certificates_only(std::uint16_t port) {
    SteamNetworkingIPAddr here;
    here.Clear();
    here.SetIPv4(0x7F000001, port);
    std::array<SteamNetworkingConfigValue_t, 1> how{};
    how[0].SetInt32(k_ESteamNetworkingConfig_IP_AllowWithoutAuth, 0);
    const HSteamListenSocket door = SteamNetworkingSockets()->CreateListenSocketIP(here, 1, how.data());
    if (door == k_HSteamListenSocket_Invalid) {
        return false;
    }
    SteamNetworkingSockets()->CloseListenSocket(door);
    return true;
}

}  // namespace trial
