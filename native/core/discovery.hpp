#pragma once
#include "net.hpp"
#include <vector>
#include <chrono>

namespace sw {
struct FoundGateway {
    std::string name, host;
    int port;
};

// Retry the same discovery nonce, without opening a robot session.
class Discovery {
public:
    Discovery() = default;
    Discovery(const Discovery&) = delete;
    ~Discovery() { net::close_socket(socket_); }
    bool start(std::uint16_t port = 7001, const char* destination = nullptr);
    void poll();
    const std::string& local_address() const { return local_; }
    const std::string& error() const { return error_; }
    const std::vector<FoundGateway>& results() const { return results_; }
private:
    net::Socket socket_ = net::kBad;
    bool send_probe();
    std::string nonce_, local_, error_;
    std::vector<std::uint32_t> targets_;
    std::uint16_t port_ = 0;
    int attempts_ = 0;
    std::chrono::steady_clock::time_point retry_;
    std::vector<FoundGateway> results_;
};
}
