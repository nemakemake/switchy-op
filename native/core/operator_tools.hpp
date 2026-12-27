#pragma once
#include "bindings.hpp"
#include <algorithm>
#include <deque>
#include <sstream>

namespace sw {
inline std::string chord(const std::set<std::string>& buttons) {
    std::string result;
    for (auto& b : buttons) result += (result.empty() ? "" : "+") + b;
    return result;
}

inline bool valid_assignments(const Profile& profile, std::string& error) {
    std::vector<std::pair<std::string, std::set<std::string>>> used;
    auto check = [&](const std::string& name, const std::string& combo) {
        std::set<std::string> keys;
        std::istringstream input(combo);
        for (std::string key; std::getline(input, key, '+');) keys.insert(key);
        if (keys.empty() || keys.count("plus") || (keys.count("l") && keys.count("r"))) {
            error = name + ": reserved or missing buttons";
            return false;
        }
        for (auto& [other, previous] : used) {
            if (std::includes(keys.begin(), keys.end(), previous.begin(), previous.end()) ||
                std::includes(previous.begin(), previous.end(), keys.begin(), keys.end())) {
                error = "Overlapping controls: " + name + " / " + other;
                return false;
            }
        }
        used.emplace_back(name, std::move(keys));
        return true;
    };
    if (!profile.deadman.empty() && !check("Deadman", profile.deadman)) return false;
    for (auto& a : profile.actions) if (!check(a.name, a.button)) return false;
    error.clear();
    return true;
}

inline bool valid_rtsp(const std::string& url) {
    if (url.empty()) return true;
    if (!url.starts_with("rtsp://") || url.size() > 512 ||
        url.find_first_of(" \t\r\n") != std::string::npos) return false;
    auto end = url.find_first_of("/?#", 7);
    auto authority = url.substr(7, end - 7);
    auto host = authority.substr(authority.rfind('@') + 1);
    if (host.empty() || host.front() == ':') return false;
    auto colon = host.find(':');
    if (colon == std::string::npos) return true;
    auto port = host.substr(colon + 1);
    if (port.empty() || port.size() > 5 || port.find_first_not_of("0123456789") != std::string::npos)
        return false;
    int number = 0;
    for (char c : port) number = number*10 + c-'0';
    return number > 0 && number <= 65535;
}

struct LinkHistory {
    std::deque<double> latency, missing;
    double next = 0;
    std::optional<double> previous;
    void sample(double now, std::optional<double> rtt, std::optional<double> gaps) {
        if (now < next) return;
        next = now + .5;
        latency.push_back(rtt.value_or(-1));
        missing.push_back(gaps && previous && *gaps >= *previous ? *gaps - *previous : -1);
        previous = gaps;
        if (latency.size() > 120) { latency.pop_front(); missing.pop_front(); }
    }
};
}
