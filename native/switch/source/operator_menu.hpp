#pragma once
#include "connections.hpp"
#include "discovery.hpp"
#include "operator_tools.hpp"
#include "quick_start_menu.hpp"
#include "video_screen.hpp"

namespace operator_menu {
constexpr auto video_path = "sdmc:/switch/switchy-op/video.json";

struct Menu {
    Screen& screen;
    PadState& pad;
    bool released = false;
    std::size_t row = 0;
    u64 input(std::size_t count) {
        padUpdate(&pad);
        auto down = screen.menu_input(padGetButtonsDown(&pad), released, count ? &row : nullptr);
        if (!released) released = padGetButtons(&pad) == 0;
        if (count && (down & (HidNpadButton_Up | HidNpadButton_StickLUp))) row = (row+count-1)%count;
        if (count && (down & (HidNpadButton_Down | HidNpadButton_StickLDown))) row = (row+1)%count;
        return down;
    }
};
constexpr u64 back = HidNpadButton_B | HidNpadButton_Plus;

inline std::optional<connections::Entry> find(Screen& screen, PadState& pad) {
    Menu menu{screen, pad};
    sw::Discovery discovery;
    std::string port = "7001";
    std::string direct;
    double until = 0;
    bool started = false;
    auto refresh = [&] {
        menu.row = 0;
        menu.released = false;
        started = discovery.start(std::uint16_t(std::atoi(port.c_str())),
                                  direct.empty() ? nullptr : direct.c_str());
        until = sw::video_now() + 3;
    };
    refresh();
    while (appletMainLoop()) {
        auto& found = discovery.results();
        auto down = menu.input(found.size());
        if (down & back) break;
        if (down & HidNpadButton_Y) {
            auto value = port;
            if (connections::text("Gateway UDP port", value, false, true) &&
                value.size() <= 5 && value.find_first_not_of("0123456789") == std::string::npos &&
                std::atoi(value.c_str()) > 0 && std::atoi(value.c_str()) <= 65535) port = value;
            refresh();
        } else if (down & HidNpadButton_R) {
            if (connections::text("Gateway IPv4 address", direct)) refresh();
            menu.released = false;
        } else if (down & HidNpadButton_X) {
            direct.clear();
            refresh();
        }
        else if ((down & HidNpadButton_A) && !found.empty()) {
            auto& g = found[menu.row];
            connections::Entry e{g.name, g.host, "", g.port};
            if (connections::text("Key for selected gateway", e.key, true) && connections::valid(e))
                return e;
            menu.released = false;
        }
        bool searching = started && sw::video_now() < until;
        if (searching) discovery.poll();
        std::vector<ui::Item> rows;
        for (auto& g : found) rows.push_back({g.name, g.host + ":" + std::to_string(g.port)});
        auto local = discovery.local_address();
        auto label = direct.empty() ? (local.empty() ? "LAN" : "Switch: " + local) : "PC: " + direct;
        screen.show({"Nearby robots", label + "   /   UDP " + port, rows, menu.row,
                     {{"A","Save gateway"},{"X","Search LAN"},{"R","Check IP"},{"Y","UDP port"},{"B","Back"}},
                     !started ? discovery.error() : searching ? "Searching..." :
                     found.empty() ? "No replies. Check Wi-Fi and UDP port. R: check IP, X: search LAN." :
                     "Verify the address before saving. Discovery does not authenticate the robot."});
    }
    return {};
}

inline void video(Screen& screen, PadState& pad, sw::Json data) {
    Menu menu{screen,pad};
    if (!data.is_object()) data = sw::Json::object();
    bool enabled = data.bool_or("enabled",true), required = data.bool_or("require_video",true);
    bool graphs = data.bool_or("link_graphs",false), confirm = false;
    auto url = data.string_or("url","");
    std::string message = "Changes apply to the next session. X saves, B discards.";
    while (appletMainLoop()) {
        auto down = menu.input(confirm ? 0 : 4);
        if (down & back) {
            if (!confirm) return;
            confirm = false;
            menu.released = false;
        } else if ((!confirm && (down & HidNpadButton_X)) || (confirm && (down & HidNpadButton_A))) {
            if (!sw::valid_rtsp(url)) message = "Use rtsp://host:port/path or reset the URL with Y.";
            else if (!confirm && (!enabled || !required)) {
                confirm = true;
                menu.released = false;
            } else {
                data["enabled"] = sw::Json::of(enabled);
                data["require_video"] = sw::Json::of(required);
                data["url"] = sw::Json::of(url);
                data["link_graphs"] = sw::Json::of(graphs);
                if (sw::save_json_file(data,video_path,message)) return;
                confirm = false;
            }
        } else if (!confirm && (down & HidNpadButton_Y)) url.clear();
        else if (!confirm && (down & HidNpadButton_A)) {
            if (menu.row == 0) enabled = !enabled;
            if (menu.row == 1) required = !required;
            if (menu.row == 2) { connections::text("RTSP stream URL",url); menu.released = false; }
            if (menu.row == 3) graphs = !graphs;
        }
        if (confirm) screen.show({"Confirm video mode","DRIVE INTERLOCK",
            {{"Movement without live video",enabled ? "Live video optional" : "Camera disabled"}},
            0,{{"A","Confirm save"},{"B","Cancel"}},"The camera will no longer block motion if video is lost.",true});
        else screen.show({"Video & link","SESSION OPTIONS",
            {{"Camera",enabled?"On":"Off"},{"Require live video",required?"Yes":"No"},
             {"RTSP source",url.empty()?"Automatic / gateway:8554/robot":url.find('@') == std::string::npos ? url : "Custom URL (credentials hidden)"},
             {"Initial panel",graphs?"Link graphs":"Telemetry"}},menu.row,
            {{"A","Change"},{"Y","Automatic URL"},{"X","Save"},{"B","Discard"}},message});
    }
}

using Reader = sw::InputState (*)(PadState&);

inline void diagnostics(Screen& screen, PadState& pad, Reader read, const sw::Profile* profile) {
    sw::Bindings bindings(profile ? *profile : sw::Profile{});
    std::string last = "None";
    bool released = false;
    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus) return;
        auto input = read(pad);
        if (!released) released = padGetButtons(&pad) == 0;
        if (!released) input.buttons.clear();
        auto out = bindings.update(input,sw::video_now(),sw::Json::object());
        for (auto& action : out.requests) last = action.name;
        std::string held;
        for (auto& name : out.held) held += name + " ";
        auto pair = [](double x, double y) {
            char values[80];
            std::snprintf(values,sizeof values,"%+.3f     /     %+.3f",x,y);
            return std::string(values);
        };
        auto keys = sw::chord(input.buttons);
        screen.show({"Controller test",padIsConnected(&pad)?"OFFLINE   /   NO COMMANDS SENT":"CONTROLLER DISCONNECTED",
            {{"Left stick   X / Y",pair(input.axes["left_x"],input.axes["left_y"])},
             {"Right stick   X / Y",pair(input.axes["right_x"],input.axes["right_y"])},
             {"Buttons",keys.empty()?"None":keys},
             {"Drive / turn after profile",profile ? pair(out.vx,out.wz) : "No profile"},
             {"Held / last action", (held.empty()?"None":held)+" / "+last}},0,{},
             std::string("+: back     /     Deadman: ") + (!profile ? "No profile" :
             profile->deadman.empty() ? "Not assigned" : out.deadman ? "Pressed":"Released")});
    }
}

// Capture physical buttons directly, including B, Minus and the menu shortcuts.
inline std::string capture(Screen& screen, PadState& pad, Reader read) {
    bool released = false;
    std::set<std::string> keys;
    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break;
        auto input = read(pad);
        if (!padIsConnected(&pad)) { keys.clear(); released = false; }
        else if (!released) released = padGetButtons(&pad) == 0;
        else if (!input.buttons.empty()) {
            if (input.buttons.size() >= keys.size()) keys = input.buttons;
        } else if (!keys.empty()) return sw::chord(keys);
        screen.show({"Assign buttons","RELEASE TO ACCEPT",
            {{"Button or chord",keys.empty() ? "Press buttons together" : sw::chord(keys)}},
            0,{},"+: cancel    /    L+R and + are reserved."});
    }
    return {};
}

inline void edit(Screen& screen, PadState& pad, Reader read, sw::Profile& profile,
                 sw::Json& source, const char* path) {
    Menu menu{screen,pad};
    auto draft = source;
    auto parsed = profile;
    std::string message = "Select a control, then press A. Save with X.";
    while (appletMainLoop()) {
        auto down = menu.input(parsed.actions.size()+1);
        if (down & back) return;
        if (down & HidNpadButton_A) {
            auto combo = capture(screen,pad,read);
            menu.released = false;
            if (!combo.empty()) {
                if (!menu.row) draft["drive"]["deadman"] = sw::Json::of(combo);
                else draft["actions"][parsed.actions[menu.row-1].name]["button"] = sw::Json::of(combo);
                auto updated = sw::profile_from_json(draft,message);
                if (updated) parsed = std::move(*updated);
                if (sw::valid_assignments(parsed,message)) message = "Modified. Press X to save.";
            }
        } else if ((down & HidNpadButton_X) && sw::valid_assignments(parsed,message)) {
            if (sw::json_dump(draft) == sw::json_dump(source)) message = "No changes to save.";
            else if (sw::install_profile(draft,path,profile,message)) {
                auto last = sw::load_last_session(quick_start::path);
                bool same = last && sw::json_dump(last->profile_json) == sw::json_dump(source);
                source = draft;
                if (same && !sw::remember_session(quick_start::path,last->endpoint,draft,message))
                    message = "Saved. Quick start still has the old controls. Use Connections.";
                else message = "Saved to profile.json. Previous profile backed up.";
            }
        }
        std::vector<ui::Item> rows{{"Deadman",parsed.deadman.empty()?"Not assigned":parsed.deadman}};
        for (auto& a : parsed.actions) rows.push_back({a.name,a.button+"   /   "+a.trigger});
        screen.show({"Button mapping","CONTROL PROFILE",rows,menu.row,
                     {{"A","Assign"},{"X","Save"},{"B","Back"}},message});
    }
}

inline std::optional<connections::Entry> open(Screen& screen, PadState& pad, Reader read,
        sw::Profile& profile, sw::Json& source, const char* path) {
    Menu menu{screen,pad};
    while (appletMainLoop()) {
        auto down = menu.input(4);
        if (down & back) break;
        if (down & HidNpadButton_A) {
            if (menu.row == 0) {
                if (auto entry = find(screen,pad)) return entry;
            } else if (menu.row == 1) edit(screen,pad,read,profile,source,path);
            else if (menu.row == 2) {
                bool missing = false;
                auto data = sw::read_settings(video_path, missing);
                video(screen,pad,data.value_or(sw::Json::object()));
            } else diagnostics(screen,pad,read,&profile);
            menu.released = false;
        }
        screen.show(ui::tools_page(menu.row));
    }
    return {};
}
} // namespace operator_menu
