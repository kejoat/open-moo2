// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/net/library_line.hpp"

#include <steam/steamnetworkingsockets.h>
#include <steam/steamnetworkingsockets_flat.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <deque>
#include <map>
#include <optional>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"

namespace openmoo2::net {
namespace {

// Channel cuts its messages to this size; the library cuts them again to what a network carries.
constexpr std::size_t kPacket = std::size_t{32} << 10U;
constexpr int kMostAtTheDoor = 64;                   // that nobody has accepted yet
constexpr int kPortTries = 11;                       // of one port ...
constexpr std::chrono::milliseconds kPortAgain{25};  // ... with this between two of them
constexpr int kBuffer = 4 << 20;                     // bytes that wait here to be sent
constexpr int kRate = 1 << 20;   // bytes in a second: the library measures nothing, it sends at the rate it is told
constexpr int kSilence = 15000;  // ms, as Channel::kSilentAfter

constexpr std::size_t kMostLeaving = 64;                       // closed lines that still send
constexpr SteamNetworkingMicroseconds kLastWords = 3'000'000;  // for so long

bool library_runs = false;

// Only the library's plain C functions are used: it is built without the type information that the sanitizers want for
// calls through its classes.
ISteamNetworkingSockets* sockets() {
    return SteamAPI_SteamNetworkingSockets_v009();
}
ISteamNetworkingUtils* utils() {
    return SteamAPI_SteamNetworkingUtils_v003();
}

}  // namespace

// An open port. The library ends every connection that came through a port when that is closed, so it stays open until
// the last of them is gone; whoever comes after stop_listening() is sent away.
struct LibraryPort : std::enable_shared_from_this<LibraryPort> {
    LibraryPort(HSteamListenSocket s, const LibraryWay& w) : socket(s), way(w) { all()[s] = this; }
    ~LibraryPort() {
        all().erase(socket);
        if (library_runs) {
            SteamAPI_ISteamNetworkingSockets_CloseListenSocket(sockets(), socket);
        }
    }
    LibraryPort(const LibraryPort&) = delete;
    LibraryPort& operator=(const LibraryPort&) = delete;
    static std::map<HSteamListenSocket, LibraryPort*>& all() {
        static std::map<HSteamListenSocket, LibraryPort*> doors;
        return doors;
    }
    HSteamListenSocket socket;
    LibraryWay way;
    bool takes_new = true;
    std::deque<HSteamNetConnection> waiting{};
};

namespace {

std::optional<Reach> most_allowed = Reach::others;  // LineLibrary::limit

AddressBytes bytes_of(const SteamNetworkingIPAddr& address) {
    AddressBytes out{};
    std::ranges::copy(address.m_ipv6, out.begin());
    return out;
}

// Called by RunCallbacks() in our own thread: somebody has come. Whoever is too far away is sent off before the line is
// accepted and before anything of this program has looked at it.
void changed(SteamNetConnectionStatusChangedCallback_t* news) {
    if (news->m_eOldState != k_ESteamNetworkingConnectionState_None ||
        news->m_info.m_eState != k_ESteamNetworkingConnectionState_Connecting) {
        return;
    }
    const auto door = LibraryPort::all().find(news->m_info.m_hListenSocket);
    if (door == LibraryPort::all().end()) {
        return;  // a connection of our own
    }
    if (!within(reach_of(bytes_of(news->m_info.m_addrRemote)), door->second->way.reach)) {
        SteamAPI_ISteamNetworkingSockets_CloseConnection(sockets(), news->m_hConn, 0, nullptr, false);
        return;
    }
    if (!door->second->takes_new || door->second->waiting.size() >= kMostAtTheDoor) {
        SteamAPI_ISteamNetworkingSockets_CloseConnection(sockets(), news->m_hConn, 0, "full", false);
        return;
    }
    door->second->waiting.push_back(news->m_hConn);
}

// A closed line with something left to send. The library's own way of doing that has no end: whoever never confirms a
// packet but goes on sending could keep thousands of them alive, and then nobody else gets in.
struct Leaving {
    HSteamNetConnection line = k_HSteamNetConnection_Invalid;
    SteamNetworkingMicroseconds until = 0;
    std::shared_ptr<LibraryPort> door{};  // the port stays open for it
    bool known = false;                   // no stranger's
};
std::vector<Leaving>& leaving_lines() {
    static std::vector<Leaving> all;
    return all;
}
bool has_left(const Leaving& l) {
    SteamNetConnectionRealTimeStatus_t now;
    const bool stands = SteamAPI_ISteamNetworkingSockets_GetConnectionRealTimeStatus(sockets(), l.line, &now, 0,
                                                                                     nullptr) == k_EResultOK &&
                        (now.m_eState == k_ESteamNetworkingConnectionState_Connecting ||
                         now.m_eState == k_ESteamNetworkingConnectionState_FindingRoute ||
                         now.m_eState == k_ESteamNetworkingConnectionState_Connected);
    if (stands && now.m_cbPendingReliable + now.m_cbSentUnackedReliable > 0 &&
        SteamAPI_ISteamNetworkingUtils_GetLocalTimestamp(utils()) < l.until) {
        return false;
    }
    SteamAPI_ISteamNetworkingSockets_CloseConnection(sockets(), l.line, 0, nullptr, false);
    return true;
}
void let_leave(HSteamNetConnection line, std::shared_ptr<LibraryPort> door, bool known) {
    auto& all = leaving_lines();
    if (all.size() >= kMostLeaving) {
        // Many strangers who are sent away must not take a goodbye with them.
        const auto stranger = std::ranges::find(all, false, &Leaving::known);
        const auto goes = stranger != all.end() ? stranger : all.begin();
        SteamAPI_ISteamNetworkingSockets_CloseConnection(sockets(), goes->line, 0, nullptr, false);
        all.erase(goes);
    }
    all.push_back({.line = line,
                   .until = SteamAPI_ISteamNetworkingUtils_GetLocalTimestamp(utils()) + kLastWords,
                   .door = std::move(door),
                   .known = known});
}

// An array: gcc 13 warns without reason when a vector of these grows in an optimised build.
std::array<SteamNetworkingConfigValue_t, 8> settings(int first_packets) {
    std::array<SteamNetworkingConfigValue_t, 8> out{};
    std::size_t next = 0;
    const auto number = [&](ESteamNetworkingConfigValue what, int value) { out.at(next++).SetInt32(what, value); };
    number(k_ESteamNetworkingConfig_Unencrypted, 0);  // never without encryption (S53)
    number(k_ESteamNetworkingConfig_TimeoutInitial, kSilence);
    number(k_ESteamNetworkingConfig_TimeoutConnected, kSilence);
    number(k_ESteamNetworkingConfig_SendBufferSize, kBuffer);
    // What somebody can make this computer keep for one line that is not read (the library's own limits, read in its
    // source, v1.6.1; what goes beyond them it drops): 1000 messages (RecvBufferMessages) and 1 MiB of them
    // (RecvBufferSize), and as much again that is being put together. So about 2 MiB, and at most 64 such lines have no
    // proof (WordHost::kMostUnproven).
    number(k_ESteamNetworkingConfig_RecvMaxMessageSize, first_packets > 0 ? first_packets : static_cast<int>(kPacket));
    number(k_ESteamNetworkingConfig_SendRateMin, kRate);
    number(k_ESteamNetworkingConfig_SendRateMax, kRate);
    out.at(next).SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, reinterpret_cast<void*>(&changed));
    return out;
}

class LibraryConnection final : public Connection {
public:
    LibraryConnection(HSteamNetConnection line, int cut_after, std::shared_ptr<LibraryPort> door = {})
        : line_(line), cut_after_(cut_after), door_(std::move(door)) {}
    ~LibraryConnection() override { close(); }

    void send(std::span<const std::uint8_t> packet) override {
        if (closed_ || packet.size() > kPacket) {
            return;
        }
        if (cut_after_ > 0 && ++sent_ > cut_after_) {
            SteamAPI_ISteamNetworkingSockets_CloseConnection(sockets(), line_, 0, "cut", false);
            closed_ = true;
            return;
        }
        const EResult went = SteamAPI_ISteamNetworkingSockets_SendMessageToConnection(
            sockets(), line_, packet.data(), static_cast<uint32>(packet.size()), k_nSteamNetworkingSend_ReliableNoNagle,
            nullptr);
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
        if (SteamAPI_ISteamNetworkingSockets_GetConnectionInfo(sockets(), line_, &info) &&
            (info.m_eState == k_ESteamNetworkingConnectionState_Connecting ||
             info.m_eState == k_ESteamNetworkingConnectionState_FindingRoute ||
             info.m_eState == k_ESteamNetworkingConnectionState_Connected)) {
            return true;
        }
        look();  // what came before the end can still be read
        return next_.has_value();
    }
    // Everything sent before still goes out (LineLibrary::look_after).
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
        SteamAPI_ISteamNetworkingUtils_SetConnectionConfigValueInt32(
            utils(), line_, k_ESteamNetworkingConfig_RecvMaxMessageSize, static_cast<int>(kPacket));
    }
    [[nodiscard]] Origin address() const {
        SteamNetConnectionInfo_t info;
        if (closed_ || !SteamAPI_ISteamNetworkingSockets_GetConnectionInfo(sockets(), line_, &info)) {
            return {};
        }
        return origin_of(bytes_of(info.m_addrRemote));
    }
    [[nodiscard]] std::optional<LineFacts> facts() const {
        SteamNetConnectionInfo_t info;
        if (closed_ || !SteamAPI_ISteamNetworkingSockets_GetConnectionInfo(sockets(), line_, &info) ||
            info.m_eState != k_ESteamNetworkingConnectionState_Connected) {
            return std::nullopt;
        }
        return LineFacts{.encrypted = (info.m_nFlags & k_nSteamNetworkConnectionInfoFlags_Unencrypted) == 0,
                         .knows_the_other = (info.m_nFlags & k_nSteamNetworkConnectionInfoFlags_Unauthenticated) == 0};
    }

private:
    void look() const {
        SteamNetworkingMessage_t* message = nullptr;
        if (closed_ || next_ ||
            SteamAPI_ISteamNetworkingSockets_ReceiveMessagesOnConnection(sockets(), line_, &message, 1) != 1) {
            return;
        }
        const auto* data = static_cast<const std::uint8_t*>(message->m_pData);
        next_.emplace(data, data + message->m_cbSize);
        message->Release();
    }

    HSteamNetConnection line_;
    int cut_after_;
    std::shared_ptr<LibraryPort> door_;  // it came through
    int sent_ = 0;
    bool closed_ = false;
    bool known_ = false;  // has shown his proof
    mutable std::optional<std::vector<std::uint8_t>> next_{};
};

}  // namespace

void LineLibrary::limit(std::optional<Reach> most) noexcept {
    most_allowed = most && most_allowed ? std::optional{std::min(*most, *most_allowed)} : std::nullopt;
}

LineLibrary::LineLibrary(const LineWeather& first) {
    SteamNetworkingErrMsg error{};
    library_runs = GameNetworkingSockets_Init(nullptr, error);
    if (!library_runs) {
        OPENMOO2_LOG_ERROR("net", "the network library does not start: {}", error);
        return;
    }
    weather(first);
}

void LineLibrary::weather(const LineWeather& now) {
    SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValueFloat(utils(), k_ESteamNetworkingConfig_FakePacketLoss_Send,
                                                             now.lost);
    SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValueFloat(utils(), k_ESteamNetworkingConfig_FakePacketDup_Send,
                                                             now.twice);
    SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValueFloat(utils(), k_ESteamNetworkingConfig_FakePacketReorder_Send,
                                                             now.mixed);
    SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValueInt32(utils(), k_ESteamNetworkingConfig_FakePacketReorder_Time,
                                                             now.late);
    SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValueInt32(utils(), k_ESteamNetworkingConfig_FakePacketLag_Send,
                                                             now.delay);
    if (now.jitter > 0) {
        SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValueFloat(
            utils(), k_ESteamNetworkingConfig_FakePacketJitter_Send_Avg, now.jitter);
        SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValueFloat(
            utils(), k_ESteamNetworkingConfig_FakePacketJitter_Send_Max, now.jitter * 5);
        SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValueFloat(
            utils(), k_ESteamNetworkingConfig_FakePacketJitter_Send_Pct, 100);
    }
}

LineLibrary::~LineLibrary() {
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
void LineLibrary::look_after() {
    if (library_runs) {
        SteamAPI_ISteamNetworkingSockets_RunCallbacks(sockets());
        std::erase_if(leaving_lines(), has_left);
    }
}
std::size_t LineLibrary::leaving() noexcept {
    return leaving_lines().size();
}
bool LineLibrary::started() noexcept {
    return library_runs;
}

LibraryConnector::LibraryConnector(LibraryWay way) : way_(way) {}
LibraryConnector::~LibraryConnector() {
    stop_listening();
}

Expected<std::string, std::string> LibraryConnector::listen() {
    const std::string place = text_of_ipv4(way_.address) + ":" + std::to_string(way_.port);
    if (!most_allowed || (*most_allowed != Reach::others && !within(reach_of(way_.address), *most_allowed))) {
        return Unexpected{"nothing listens on " + place + ": this program may not open a port there"};
    }
    // One address of this computer, never all of them, and none that everybody on the internet reaches.
    if (!may_listen_on(way_.address, way_.reach)) {
        return Unexpected{"nothing listens on " + place + ": that is no address at home"};
    }
    if (door_) {
        return place;
    }
    // The port may still be open for those who came before stop_listening().
    for (const auto& [socket, door] : LibraryPort::all()) {
        if (door->way.port == way_.port && door->way.address == way_.address &&
            door->way.first_packets == way_.first_packets && !door->takes_new) {
            door->takes_new = true;
            door->way.reach = way_.reach;
            door_ = door->shared_from_this();
            return place;
        }
    }
    SteamNetworkingIPAddr here;
    here.Clear();
    here.SetIPv4(way_.address, way_.port);
    const auto how = settings(way_.first_packets);
    // The library gives a closed port back a little later, in its own thread: a game that is opened again at once waits
    // for that, for a quarter of a second at most.
    HSteamListenSocket socket = k_HSteamListenSocket_Invalid;
    for (int n = 0; library_runs && socket == k_HSteamListenSocket_Invalid && n < kPortTries; ++n) {
        if (n > 0) {
            std::this_thread::sleep_for(kPortAgain);
        }
        socket = SteamAPI_ISteamNetworkingSockets_CreateListenSocketIP(sockets(), here, static_cast<int>(how.size()),
                                                                       how.data());
    }
    if (socket == k_HSteamListenSocket_Invalid) {
        return Unexpected{"nothing listens on " + place};
    }
    door_ = std::make_shared<LibraryPort>(socket, way_);
    return place;
}

Expected<std::string, std::string> LibraryConnector::open_at(std::uint32_t address, Reach most) {
    if (door_ && address == way_.address) {
        let_in(most);
        return listen();
    }
    // First the new port, then the old one goes: it stays when the new one cannot be opened.
    const std::uint32_t before = way_.address;
    auto old = std::exchange(door_, nullptr);
    way_.address = address;
    way_.reach = most;
    auto place = listen();
    std::swap(old, door_);  // `old` is the new one now
    if (place) {
        stop_listening();
        door_ = std::move(old);
        return place;
    }
    way_.address = before;
    if (may_listen_on(before, most)) {
        let_in(most);
    } else {
        stop_listening();
    }
    return place;
}

void LibraryConnector::let_in(Reach most) {
    way_.reach = most;
    if (!door_) {
        return;
    }
    door_->way.reach = most;
    std::erase_if(door_->waiting, [most](HSteamNetConnection line) {
        SteamNetConnectionInfo_t info;
        if (SteamAPI_ISteamNetworkingSockets_GetConnectionInfo(sockets(), line, &info) &&
            within(reach_of(bytes_of(info.m_addrRemote)), most)) {
            return false;
        }
        SteamAPI_ISteamNetworkingSockets_CloseConnection(sockets(), line, 0, nullptr, false);
        return true;
    });
}

void LibraryConnector::stop_listening() {
    if (!door_) {
        return;
    }
    door_->takes_new = false;
    for (const HSteamNetConnection line : std::exchange(door_->waiting, {})) {
        SteamAPI_ISteamNetworkingSockets_CloseConnection(sockets(), line, 0, nullptr, false);
    }
    door_.reset();
}

std::unique_ptr<Connection> LibraryConnector::accept() {
    LineLibrary::look_after();
    while (library_runs && door_ && !door_->waiting.empty()) {
        const HSteamNetConnection next = door_->waiting.front();
        door_->waiting.pop_front();
        if (SteamAPI_ISteamNetworkingSockets_AcceptConnection(sockets(), next) == k_EResultOK) {
            return std::make_unique<LibraryConnection>(next, way_.cut_after, door_);
        }
        SteamAPI_ISteamNetworkingSockets_CloseConnection(sockets(), next, 0, nullptr, false);  // gone again meanwhile
    }
    return nullptr;
}

std::unique_ptr<Connection> LibraryConnector::connect(const std::string& place) {
    SteamNetworkingIPAddr there;
    there.Clear();
    if (!library_runs || !there.ParseString(place.c_str()) || there.m_port == 0 ||
        !within(reach_of(bytes_of(there)), way_.reach) || !most_allowed ||
        !within(reach_of(bytes_of(there)), *most_allowed)) {
        return nullptr;  // no place, or one that is farther away than this program may call
    }
    LineLibrary::look_after();
    const auto how = settings(way_.first_packets);
    const HSteamNetConnection line =
        SteamAPI_ISteamNetworkingSockets_ConnectByIPAddress(sockets(), there, static_cast<int>(how.size()), how.data());
    return line == k_HSteamNetConnection_Invalid ? nullptr : std::make_unique<LibraryConnection>(line, way_.cut_after);
}

std::optional<LineFacts> facts_of(const Connection& line) {
    const auto* ours = dynamic_cast<const LibraryConnection*>(&line);
    return ours != nullptr ? ours->facts() : std::nullopt;
}

Origin address_of(const Connection& line) {
    const auto* ours = dynamic_cast<const LibraryConnection*>(&line);
    return ours != nullptr ? ours->address() : Origin{};
}
void take_large(Connection& line) {
    if (auto* ours = dynamic_cast<LibraryConnection*>(&line)) {
        ours->take_large();
    }
}

}  // namespace openmoo2::net
