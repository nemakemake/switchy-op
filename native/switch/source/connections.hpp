#pragma once
#include "dashboard.hpp"

#include <switch.h>
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <sstream>
#include <optional>
#include <string>
#include <vector>
#include "json.hpp"
#include "bindings.hpp"
#include "profile_sync.hpp"

namespace connections {
constexpr const char* path = "sdmc:/switch/switchy-op/connections.json";
struct Entry {
    std::string name, host, key;
    int port = 7000;
};

inline bool valid(const Entry& e) {
    return !e.name.empty() && e.name.size() <= 120 && !e.host.empty() &&
        e.host.size() <= 120 && e.host.find_first_of(" \t\r\n/:") == std::string::npos &&
        e.port > 0 && e.port <= 65535 && !e.key.empty() && e.key.size() <= 120;
}

inline bool save(const std::vector<Entry>& entries, std::size_t selected, std::string& error) {
    sw::Json root = sw::Json::object(), list = sw::Json::array();
    for (const auto& e : entries) {
        sw::Json item = sw::Json::object();
        item["name"] = sw::Json::of(e.name);
        item["host"] = sw::Json::of(e.host);
        item["port"] = sw::Json::of(e.port);
        item["key"] = sw::Json::of(e.key);
        list.push(item);
    }
    root["entries"] = list;
    root["selected"] = sw::Json::of(double(selected));
    return sw::save_json_file(root, path, error);
}

inline bool text(const char* title, std::string& value, bool secret = false,
                 bool numeric = false) {
    SwkbdConfig keyboard;
    if (R_FAILED(swkbdCreate(&keyboard, 0))) return false;
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, title);
    swkbdConfigSetInitialText(&keyboard, value.c_str());
    swkbdConfigSetStringLenMin(&keyboard, 1);
    swkbdConfigSetStringLenMax(&keyboard, numeric ? 5 : 120);
    if (numeric) swkbdConfigSetType(&keyboard, SwkbdType_NumPad);
    if (secret) swkbdConfigSetPasswordFlag(&keyboard, 1);
    char output[512] = {};
    Result result = swkbdShow(&keyboard, output, sizeof output);
    swkbdClose(&keyboard);
    if (R_FAILED(result)) return false;
    value = output;
    return true;
}

inline bool edit(Entry& e) {
    std::string port = std::to_string(e.port);
    if (!text("Connection name", e.name) || !text("IPv4 address or hostname", e.host) ||
        !text("TCP port (1-65535)", port, false, true) || !text("Gateway key", e.key, true))
        return false;
    if (port.empty() || port.find_first_not_of("0123456789") != std::string::npos || port.size() > 5)
        return false;
    e.port = std::atoi(port.c_str());
    return valid(e);
}

// No client exists while this menu is active. Controller input cannot reach the robot.
template<class Screen>
std::optional<Entry> choose(Screen& screen, PadState& pad, const sw::Profile& profile,
                            const std::function<bool()>& import_profile,
                            const std::function<std::optional<Entry>()>& tools) {
    std::vector<Entry> entries;
    std::size_t selected = 0;
    std::string message;
    bool missing = false;
    auto root = sw::read_settings(path, missing);
    if (!missing) {
        const auto* list = root ? root->find("entries") : nullptr;
        if (!list || list->type != sw::Json::Type::Array) {
            message = "Cannot read connections.json. Original file kept until you save.";
        } else {
            for (const auto& item : list->items) {
                double port = item.number_or("port", 0);
                if (!std::isfinite(port) || port < 1 || port > 65535 || std::floor(port) != port)
                    continue;
                Entry e{item.string_or("name", ""), item.string_or("host", ""),
                        item.string_or("key", ""), int(port)};
                if (valid(e) && entries.size() < 32) entries.push_back(e);
            }
            double index = root->number_or("selected", 0);
            if (index >= 0 && index < entries.size()) selected = std::size_t(index);
        }
    } else {
        entries.push_back({"Profile gateway", profile.host, profile.key, profile.port});
        message = "Imported profile.json. A connects and saves this entry.";
    }
    bool confirm = false;
    // Consume the chord that opened the manager.
    bool released = false;
    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 held = padGetButtons(&pad), down = padGetButtonsDown(&pad);
        down = screen.menu_input(down, released, confirm ? nullptr : &selected);
        if (!released) released = held == 0;
        if (down & HidNpadButton_Plus) return std::nullopt;
        if (confirm) {
            if (down & HidNpadButton_B) confirm = false;
            else if (down & HidNpadButton_A) {
                auto updated = entries;
                updated.erase(updated.begin() + selected);
                std::size_t next = updated.empty() ? 0 : std::min(selected, updated.size() - 1);
                if (save(updated, next, message)) {
                    entries = std::move(updated); selected = next; message = "Deleted.";
                }
                confirm = false;
            }
        } else {
            if (down & HidNpadButton_ZR) {
                if (auto added = tools()) {
                    auto found = std::find_if(entries.begin(),entries.end(),[&](const Entry& e) {
                        return e.host == added->host && e.port == added->port;
                    });
                    if (found != entries.end()) {
                        selected = std::size_t(found-entries.begin());
                        message = "Already saved. R edits the existing key.";
                    } else if (entries.size() >= 32) message = "Maximum 32 connections.";
                    else {
                        entries.push_back(*added);
                        if (save(entries, entries.size()-1, message)) {
                            selected = entries.size()-1;
                            message = "Gateway saved. A connects.";
                        } else entries.pop_back();
                    }
                }
                released = false;
                continue;
            }
            if ((down & HidNpadButton_L) && import_profile) {
                message = import_profile() ? "Control profile downloaded and applied." : "Profile unchanged.";
                released = false;
                continue;
            }
            if (!entries.empty()) {
                if (down & (HidNpadButton_Up | HidNpadButton_StickLUp))
                    selected = (selected + entries.size() - 1) % entries.size();
                if (down & (HidNpadButton_Down | HidNpadButton_StickLDown))
                    selected = (selected + 1) % entries.size();
                if (down & HidNpadButton_Y) { confirm = true; released = false; down = 0; }
                if (down & HidNpadButton_A) {
                    if (save(entries, selected, message)) return entries[selected];
                }
            }
            bool add = down & HidNpadButton_X;
            bool modify = (down & HidNpadButton_R) && !entries.empty();
            if (add || modify) {
                if (add && entries.size() >= 32) message = "Maximum 32 connections.";
                else {
                    Entry e = modify ? entries[selected] : Entry{"New gateway", "", profile.key, 7000};
                    if (edit(e)) {
                        auto updated = entries;
                        std::size_t next = selected;
                        if (modify) updated[selected] = e;
                        else { updated.push_back(e); next = updated.size() - 1; }
                        if (save(updated, next, message)) {
                            entries = std::move(updated); selected = next; message = "Saved.";
                        }
                    } else message = "Cancelled or invalid input. Changes not applied.";
                    released = false;
                }
            }
        }
        std::vector<ui::Item> rows;
        for (auto& e : entries) rows.push_back({e.name, e.host + ":" + std::to_string(e.port)});
        if (confirm) {
            screen.show({"Delete connection?", "SELECTED GATEWAY", {rows[selected]}, 0,
                         {{"A", "Delete permanently"}, {"B", "Cancel"}},
                         "This connection will be removed from the SD card.", true});
        } else {
            std::vector<ui::Action> actions;
            if (!rows.empty()) actions.push_back({"A", "Connect"});
            actions.push_back({"X", "Add gateway"});
            if (!rows.empty()) {
                actions.push_back({"R", "Edit gateway"});
                actions.push_back({"Y", "Delete gateway"});
            }
            actions.push_back({"L", "Wi-Fi profiles"});
            actions.push_back({"ZR", "Tools"});
            screen.show({"Connections", rows.empty() ? "NO SAVED GATEWAYS" : "GATEWAYS    /    D-pad or left stick to select",
                         rows, selected, actions, "+: exit    /    " + message});
        }
    }
    return std::nullopt;
}
} // namespace connections
