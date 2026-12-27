#pragma once
#include "dashboard.hpp"
#include "profile_sync.hpp"
#include <fstream>
#include <iterator>

namespace ui {
struct Preferences {
    Theme theme = Theme::Red;
    bool motion = true, sound = true, rumble = true, splash = true;

    void load(const std::string& path) {
        sw::recover_profile(path);
        std::ifstream in(path, std::ios::binary);
        auto data = sw::json_parse(std::string(std::istreambuf_iterator<char>(in), {}));
        if (!data) return;
        for (auto t : {Theme::Red, Theme::Night, Theme::Citrus})
            if (data->string_or("theme", "") == palette(t).name) theme = t;
        motion = data->bool_or("motion", true);
        sound = data->bool_or("sound", true);
        rumble = data->bool_or("rumble", true);
        splash = data->bool_or("splash", true);
    }
    bool save(const std::string& path, std::string& error) const {
        auto data = sw::Json::object();
        data["theme"] = sw::Json::of(palette(theme).name);
        data["motion"] = sw::Json::of(motion);
        data["sound"] = sw::Json::of(sound);
        data["rumble"] = sw::Json::of(rumble);
        data["splash"] = sw::Json::of(splash);
        return sw::save_json_file(data, path, error);
    }
    Page page(std::size_t selected) const {
        auto value = [](bool on) { return on ? "On" : "Off"; };
        return {"Interface", "PREFERENCES", {{"Theme", palette(theme).name},
            {"Animations", value(motion)}, {"Menu sounds", value(sound)},
            {"Joy-Con vibration", value(rumble)}, {"Startup logo", value(splash)}},
            selected, {{"A", "Change"}, {"B", "Back"}},
            "Changes are saved automatically. Use the D-pad or tap a row, then choose Change."};
    }
};
} // namespace ui
