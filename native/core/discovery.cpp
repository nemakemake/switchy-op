#ifdef __SWITCH__
#include <switch.h>
#endif
#include "discovery.hpp"
#include <cerrno>
#include "json.hpp"
#include "protocol.hpp"
#include <algorithm>
#include <cmath>
#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

namespace sw {
bool Discovery::start(std::uint16_t port, const char* destination) {
    results_.clear();
    targets_.clear();
    error_.clear();
    local_.clear();
    attempts_ = 0;
    port_ = port;
    net::close_socket(socket_);
    socket_ = net::kBad;
#ifdef __SWITCH__
    u32 addr = 0, mask = 0;
    if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
        if (R_SUCCEEDED(nifmGetCurrentIpConfigInfo(&addr, &mask, nullptr, nullptr, nullptr)) && addr) {
            char ip[INET_ADDRSTRLEN];
            if (inet_ntop(AF_INET, &addr, ip, sizeof ip)) local_ = ip;
            if (!destination && mask && ntohl(~mask) > 1) targets_.push_back(addr | ~mask);
        }
        nifmExit();
    }
#endif
    if (destination) {
        in_addr ip{};
        if (inet_pton(AF_INET, destination, &ip) != 1 || !ip.s_addr) {
            error_ = "Invalid IPv4 address";
            return false;
        }
        targets_.push_back(ip.s_addr);
    } else targets_.push_back(INADDR_BROADCAST);

    socket_ = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socket_ == net::kBad || !net::set_nonblocking(socket_)) {
        error_ = "UDP socket unavailable";
        return false;
    }
    int yes = 1;
    if (!destination && setsockopt(socket_, SOL_SOCKET, SO_BROADCAST,
                                   reinterpret_cast<char*>(&yes), sizeof yes)) {
        error_ = "Broadcast unavailable. Use R for direct IP.";
        return false;
    }
    sockaddr_in local{};
    local.sin_family = AF_INET;
    if (::bind(socket_, reinterpret_cast<sockaddr*>(&local), sizeof local)) {
        error_ = "Cannot bind discovery socket";
        return false;
    }
    nonce_ = random_hex(8);
    return send_probe();
}

bool Discovery::send_probe() {
    sockaddr_in peer{};
    peer.sin_family = AF_INET;
    peer.sin_port = htons(port_);
    auto request = "switchy-op/discover/1 " + nonce_;
    bool sent = false;
    for (auto target : targets_) {
        peer.sin_addr.s_addr = target;
        if (sendto(socket_, request.data(), int(request.size()), 0,
                   reinterpret_cast<sockaddr*>(&peer), sizeof peer) == int(request.size()))
            sent = true;
    }
    ++attempts_;
    retry_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(650);
    if (!sent) error_ = "UDP send failed (errno " + std::to_string(errno) + ")";
    else error_.clear();
    return sent;
}

void Discovery::poll() {
    if (socket_ == net::kBad || !attempts_) return;
    if (attempts_ < 3 && std::chrono::steady_clock::now() >= retry_) send_probe();
    for (int i = 0; i < 8 && results_.size() < 32; ++i) {
        char data[1025], host[INET_ADDRSTRLEN];
        sockaddr_in from{};
#ifdef _WIN32
        int length = sizeof from;
#else
        socklen_t length = sizeof from;
#endif
        auto n = recvfrom(socket_, data, sizeof data, 0, reinterpret_cast<sockaddr*>(&from), &length);
        if (n < 0) break;
        if (!n || n > 1024 || !inet_ntop(AF_INET, &from.sin_addr, host, sizeof host)) continue;
        auto reply = json_parse(std::string_view(data, n));
        if (!reply || reply->string_or("t", "") != "switchy-op/1" ||
            reply->string_or("nonce", "") != nonce_) continue;
        double port = reply->number_or("port", 0);
        auto name = reply->string_or("name", "");
        if (!(port >= 1 && port <= 65535 && std::floor(port) == port) ||
            name.empty() || name.size() > 120 ||
            std::any_of(name.begin(), name.end(), [](unsigned char ch) { return ch < 32; })) continue;
        if (std::none_of(results_.begin(), results_.end(), [&](auto& entry) {
                return entry.host == host && entry.port == port;
            })) results_.push_back({name, host, int(port)});
    }
}
}
