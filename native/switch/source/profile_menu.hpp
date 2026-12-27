#pragma once
#include "dashboard.hpp"
#include "connections.hpp"
#include "profile_sync.hpp"

namespace profile_menu {
constexpr const char* source_path = "sdmc:/switch/switchy-op/profile-source.json";

template<class Screen>
bool load(Screen& screen, PadState& pad, sw::Profile& profile, const char* destination) {
    sw::ProfileSource source{profile.host, profile.key, 7080};
    bool missing = false;
    auto settings = sw::read_settings(source_path, missing);
    if (settings) {
        source.host = settings->string_or("host", source.host);
        double port = settings->number_or("port", 7080);
        if (port >= 1 && port <= 65535 && std::floor(port) == port) source.port = std::uint16_t(port);
    }
    std::string port = std::to_string(source.port);
    if (!connections::text("PC IPv4 address / hostname", source.host) ||
        !connections::text("Profile server port", port, false, true) ||
        !connections::text("Profile download key (--key on PC)", source.key, true)) return false;
    if (port.empty() || port.size() > 5 || port.find_first_not_of("0123456789") != std::string::npos ||
        std::atoi(port.c_str()) < 1 || std::atoi(port.c_str()) > 65535) return false;
    source.port = std::uint16_t(std::atoi(port.c_str()));
    // Remember the address, never the download key. Failure here does not prevent downloading.
    sw::Json preferences = sw::Json::object();
    preferences["host"] = sw::Json::of(source.host);
    preferences["port"] = sw::Json::of(int(source.port));
    std::string save_error;
    sw::save_json_file(preferences, source_path, save_error);

    std::vector<std::string> names;
    std::string message;
    auto refresh = [&] {
        message.clear();
        names.clear();
        screen.show({"Wi-Fi profiles", "LOADING CATALOG", {{source.host, port}}, 0, {},
                     "Network operations may take a few seconds."});
        if (sw::list_profiles(source, names, message) && names.empty())
            message = "No valid profiles. Check the directory on the PC.";
    };
    refresh();
    std::size_t selected = 0;
    std::optional<sw::Json> pending;
    std::optional<sw::Profile> preview;
    bool released = false;
    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 held = padGetButtons(&pad), down = padGetButtonsDown(&pad);
        down = screen.menu_input(down, released, pending ? nullptr : &selected);
        if (!released) released = held == 0;
        if (down & (HidNpadButton_B | HidNpadButton_Plus)) {
            if (pending) { pending.reset(); preview.reset(); released = false; continue; }
            else return false;
        }
        if (pending && preview) {
            if (down & HidNpadButton_A) {
                if (sw::install_profile(*pending, destination, profile, message)) return true;
                pending.reset(); preview.reset(); released = false;
            }
        } else {
            if (down & HidNpadButton_X) { refresh(); selected = 0; released = false; continue; }
            if (!names.empty()) {
                if (down & (HidNpadButton_Up | HidNpadButton_StickLUp)) selected = (selected + names.size() - 1) % names.size();
                if (down & (HidNpadButton_Down | HidNpadButton_StickLDown)) selected = (selected + 1) % names.size();
                if (down & HidNpadButton_A) {
                    screen.show({"Wi-Fi profiles", "DOWNLOADING", {{names[selected], source.host}}, 0, {}, ""});
                    pending = sw::download_profile(source, names[selected], message);
                    if (pending) preview = sw::profile_from_json(*pending, message);
                    released = false;
                }
            }
        }
        if (pending && preview) {
            screen.show({"Apply profile?", "CONTROL PREVIEW",
                {{names[selected], source.host}, {"Forward axis", preview->forward.axis},
                 {"Turn axis", preview->turn.axis},
                 {"Deadman", preview->deadman.empty() ? "NONE" : preview->deadman},
                 {"Actions", std::to_string(preview->actions.size())}}, 0,
                {{"A", "Save and apply"}, {"B", "Cancel"}},
                "Backup: profile.json.bak. Saved gateway addresses will be kept."});
        } else {
            std::vector<ui::Item> rows;
            for (auto& name : names) rows.push_back({name, ""});
            screen.show({"Wi-Fi profiles", source.host + ":" + port, rows, selected,
                         {{"A", "Download"}, {"X", "Refresh"}, {"B", "Back"}},
                         message.empty() ? "D-pad or left stick to select a profile." : message});
        }
    }
    return false;
}
} // namespace profile_menu
