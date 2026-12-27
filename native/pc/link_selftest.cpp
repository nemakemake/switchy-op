// Local test peer is provided by check_link.py.
#include "../core/client.hpp"
#include "../core/discovery.hpp"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>

int main(int argc, char** argv) {
    using namespace std::chrono;
    if (!sw::net::startup()) return 2;
    if (argc == 3) {
        sw::Discovery discovery;
        if (!discovery.start(std::uint16_t(std::atoi(argv[1])), "127.0.0.1")) return 7;
        auto until = steady_clock::now() + seconds(2);
        while (discovery.results().empty() && steady_clock::now() < until) {
            discovery.poll();
            std::this_thread::sleep_for(milliseconds(10));
        }
        auto& found = discovery.results();
        if (found.size() != 1 || found.front().name != "sim-rover" ||
            found.front().host != "127.0.0.1" || found.front().port != std::atoi(argv[2])) return 8;
        std::cout << "PASS native discovery of Python gateway on loopback\n";
        return 0;
    }
    if (argc != 2) return 2;
    sw::ClientConfig config;
    config.port = std::uint16_t(std::atoi(argv[1]));
    std::string error, last;
    sw::ClientEvents events;
    events.on_log = [&](const std::string& msg) { last = msg; };
    sw::Client client(config, events);
    auto start = steady_clock::now();
    if (client.connect(error, [&] { return steady_clock::now()-start > milliseconds(150); }) ||
        error != "connection cancelled" || steady_clock::now()-start > seconds(2)) return 3;
    std::cout << "PASS cancelled stalled handshake\n";
    if (!client.connect(error)) return 4;
    client.drive(0.7, 0, true, {});
    start = steady_clock::now();
    while (client.connected() && steady_clock::now()-start < seconds(4)) {
        client.update();
        std::this_thread::sleep_for(milliseconds(10));
    }
    if (client.connected() || last.find("heartbeat timed out") == std::string::npos) return 5;
    std::cout << "PASS missing heartbeat closes session\n";
    if (!client.connect(error) || client.rtt_ms() || client.udp_gaps()) return 6;
    client.update();
    client.close();
}
