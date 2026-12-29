// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "library_line.hpp"

#include <steam/isteamnetworkingutils.h>
#include <steam/steamnetworkingsockets.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>
#include <span>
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

std::map<HSteamListenSocket, std::deque<HSteamNetConnection>>& doors() {
    static std::map<HSteamListenSocket, std::deque<HSteamNetConnection>> all;
    return all;
}

// Called by RunCallbacks() in our own thread: somebody has come.
void changed(SteamNetConnectionStatusChangedCallback_t* news) {
    if (news->m_eOldState != k_ESteamNetworkingConnectionState_None ||
        news->m_info.m_eState != k_ESteamNetworkingConnectionState_Connecting) {
        return;
    }
    const auto door = doors().find(news->m_info.m_hListenSocket);
    if (door == doors().end()) {
        return;  // a connection of our own
    }
    if (door->second.size() >= kMostAtTheDoor) {
        SteamNetworkingSockets()->CloseConnection(news->m_hConn, 0, "full", false);
        return;
    }
    door->second.push_back(news->m_hConn);
}

std::vector<SteamNetworkingConfigValue_t> settings() {
    std::vector<SteamNetworkingConfigValue_t> out;
    const auto number = [&out](ESteamNetworkingConfigValue what, int value) {
        out.emplace_back().SetInt32(what, value);
    };
    number(k_ESteamNetworkingConfig_Unencrypted, 0);  // never without encryption (S53)
    number(k_ESteamNetworkingConfig_TimeoutInitial, kSilence);
    number(k_ESteamNetworkingConfig_TimeoutConnected, kSilence);
    number(k_ESteamNetworkingConfig_SendBufferSize, kBuffer);
    number(k_ESteamNetworkingConfig_RecvMaxMessageSize, static_cast<int>(kPacket));
    number(k_ESteamNetworkingConfig_SendRateMin, kRate);
    number(k_ESteamNetworkingConfig_SendRateMax, kRate);
    out.emplace_back().SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged,
                              reinterpret_cast<void*>(&changed));
    return out;
}

class LibraryConnection final : public Connection {
public:
    LibraryConnection(HSteamNetConnection line, int cut_after) : line_(line), cut_after_(cut_after) {}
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
    // Everything sent before still goes out: the library keeps the line for it.
    void close() override {
        if (!closed_) {
            SteamNetworkingSockets()->CloseConnection(line_, 0, nullptr, true);
            closed_ = true;
        }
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
    int sent_ = 0;
    bool closed_ = false;
    mutable std::optional<std::vector<std::uint8_t>> next_{};
};

}  // namespace

Library::Library(const Weather& weather) {
    SteamNetworkingErrMsg error{};
    if (!GameNetworkingSockets_Init(nullptr, error)) {
        std::fprintf(stderr, "the network library does not start: %s\n", error);
        std::abort();
    }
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
    GameNetworkingSockets_Kill();
}

openmoo2::Expected<std::string, std::string> LibraryConnector::listen() {
    SteamNetworkingIPAddr here;
    here.Clear();
    here.SetIPv4(0x7F000001, port_);
    const auto how = settings();
    listener_ = SteamNetworkingSockets()->CreateListenSocketIP(here, static_cast<int>(how.size()), how.data());
    if (listener_ == k_HSteamListenSocket_Invalid) {
        return openmoo2::Unexpected{"nothing listens on 127.0.0.1:" + std::to_string(port_)};
    }
    doors()[listener_];
    return "127.0.0.1:" + std::to_string(port_);
}

void LibraryConnector::stop_listening() {
    if (listener_ != k_HSteamListenSocket_Invalid) {
        doors().erase(listener_);
        SteamNetworkingSockets()->CloseListenSocket(listener_);
        listener_ = k_HSteamListenSocket_Invalid;
    }
}

std::unique_ptr<Connection> LibraryConnector::accept() {
    SteamNetworkingSockets()->RunCallbacks();
    const auto door = doors().find(listener_);
    while (door != doors().end() && !door->second.empty()) {
        const HSteamNetConnection next = door->second.front();
        door->second.pop_front();
        if (SteamNetworkingSockets()->AcceptConnection(next) == k_EResultOK) {
            return std::make_unique<LibraryConnection>(next, cut_after_);
        }
        SteamNetworkingSockets()->CloseConnection(next, 0, nullptr, false);  // gone again meanwhile
    }
    return nullptr;
}

std::unique_ptr<Connection> LibraryConnector::connect(const std::string& place) {
    SteamNetworkingIPAddr there;
    there.Clear();
    if (!there.ParseString(place.c_str()) || there.m_port == 0) {
        return nullptr;
    }
    const auto how = settings();
    const HSteamNetConnection line =
        SteamNetworkingSockets()->ConnectByIPAddress(there, static_cast<int>(how.size()), how.data());
    return line == k_HSteamNetConnection_Invalid ? nullptr : std::make_unique<LibraryConnection>(line, cut_after_);
}

std::optional<Facts> facts_of(const Connection& line) {
    const auto* ours = dynamic_cast<const LibraryConnection*>(&line);
    return ours != nullptr ? ours->facts() : std::nullopt;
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
