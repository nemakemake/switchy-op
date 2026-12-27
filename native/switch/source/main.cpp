// switchy-op for Nintendo Switch (libnx): reads the controllers, drives a robot through a
// switchy-op gateway and shows the robot's state on the console screen.
//
// The protocol, key handling and button bindings live in ../../core and are the same code that is
// checked against the Python gateway on a PC (native/check_pc.sh). This file is the thin
// platform layer: input, screen, sockets start-up and the main loop.
//
// Plus quits. Everything else is mapped by the profile file:
//   sdmc:/switch/switchy-op/profile.json   (made with `switchy-op export-profile`)
#include <switch.h>

#include <chrono>
#include <sys/stat.h>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "bindings.hpp"
#include "client.hpp"
#include "control_gate.hpp"
#include "json.hpp"
#include "connections.hpp"
#include "video_screen.hpp"
#include "profile_menu.hpp"
#include "operator_menu.hpp"
#include "quick_start_menu.hpp"


// libnx defaults to returning NROs to their loader. Our dedicated HOME title
// instead needs the normal application exit handshake with the applet manager.
extern "C" u32 __nx_applet_exit_mode;

namespace {

constexpr u64 kForwarderId = 0x0100f5370a001000ULL; // tools/prepare_forwarder.py

void configure_exit() {
    u64 program = 0;
    if (R_SUCCEEDED(svcGetInfo(&program, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0)) &&
        program == kForwarderId) {
        __nx_applet_exit_mode = 1;
    }
}

constexpr const char* kProfilePath = "sdmc:/switch/switchy-op/profile.json";
constexpr double kReconnectEveryS = 3.0;
constexpr double kStickMax = 32767.0;

struct ButtonName {
    u64 mask;
    const char* name;
};

// Plus is reserved for quitting, so it is not offered to the profile.
constexpr ButtonName kButtons[] = {
    {HidNpadButton_A, "a"},         {HidNpadButton_B, "b"},        {HidNpadButton_X, "x"},
    {HidNpadButton_Y, "y"},         {HidNpadButton_L, "l"},        {HidNpadButton_R, "r"},
    {HidNpadButton_ZL, "zl"},       {HidNpadButton_ZR, "zr"},      {HidNpadButton_Minus, "minus"},
    {HidNpadButton_StickL, "l3"},   {HidNpadButton_StickR, "r3"},  {HidNpadButton_Up, "up"},
    {HidNpadButton_Down, "down"},   {HidNpadButton_Left, "left"},  {HidNpadButton_Right, "right"},
};

double now_seconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

std::string read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

sw::InputState read_input(PadState& pad) {
    sw::InputState input;
    u64 held = padGetButtons(&pad);
    for (const ButtonName& button : kButtons)
        if (held & button.mask) input.buttons.insert(button.name);

    HidAnalogStickState left = padGetStickPos(&pad, 0);
    HidAnalogStickState right = padGetStickPos(&pad, 1);
    // The Switch reports stick up as positive y; the profile convention is up = -1.
    input.axes["left_x"] = left.x / kStickMax;
    input.axes["left_y"] = -left.y / kStickMax;
    input.axes["right_x"] = right.x / kStickMax;
    input.axes["right_y"] = -right.y / kStickMax;
    return input;
}

std::string fmt(const char* format, ...) {
    char buffer[160];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    return buffer;
}

}  // namespace

int main(int, char**) {
    configure_exit();
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/switchy-op", 0777);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    Screen screen(pad);
    if (!screen.ready()) {
        consoleInit(nullptr);
        std::printf("Cannot initialize graphics or system font. Press + to exit.");
        while (appletMainLoop()) {
            padUpdate(&pad);
            if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break;
            consoleUpdate(nullptr);
        }
        consoleExit(nullptr);
        return 1;
    }
    if (!screen.startup()) return 0;
    screen.show({"Startup", "INITIALIZING", {{"Controller and network", "Please wait"}}, 0, {}, ""});
    bool sockets_ready = R_SUCCEEDED(socketInitializeDefault());
    std::deque<std::string> notices;
    auto note = [&](const std::string& text) {
        notices.push_back(text);
        while (notices.size() > 6) notices.pop_front();
    };

    sw::recover_profile(kProfilePath);
    auto json = sw::json_parse(read_file(kProfilePath));
    std::string error;
    auto profile = json ? sw::profile_from_json(*json, error) : std::nullopt;
    std::optional<connections::Entry> startup_endpoint;
    if (sockets_ready) {
        auto last = sw::load_last_session(quick_start::path);
        if (last) {
            auto choice = quick_start::choose(screen, pad, *last);
            if (choice == quick_start::Choice::Exit) {
                socketExit(); return 0;
            }
            if (choice == quick_start::Choice::Resume) {
                profile = last->profile;
                json = last->profile_json;
                const auto& e = last->endpoint;
                startup_endpoint = connections::Entry{e.name, e.host, e.key, e.port};
            }
        }
    }

    if (!profile || !sockets_ready) {
        ui::Page recovery{"Setup", "STARTUP PROBLEM", {}, 0, {}, kProfilePath, true};
        if (!sockets_ready) recovery.items.push_back({"Network unavailable", "Check Wi-Fi and restart."});
        if (!profile) recovery.items.push_back({"Profile problem", json ? error : "File missing or invalid"});
        if (sockets_ready) recovery.actions.push_back({"Y", "Wi-Fi profiles"});
        recovery.actions.push_back({"X", "Controller test"});
        recovery.actions.push_back({"+", "Exit"});
        bool released = false;
        while (appletMainLoop()) {
            padUpdate(&pad);
            u64 down = screen.menu_input(padGetButtonsDown(&pad), released);
            if (!released) released = padGetButtons(&pad) == 0;
            if (down & HidNpadButton_Plus) break;
            if (down & HidNpadButton_X) {
                released = false;
                operator_menu::diagnostics(screen,pad,read_input,profile ? &*profile : nullptr);
            } else if (sockets_ready && (down & HidNpadButton_Y)) {
                released = false;
                sw::Profile imported;
                if (profile_menu::load(screen, pad, imported, kProfilePath)) {
                    profile = std::move(imported);
                    json = sw::json_parse(read_file(kProfilePath));
                    break;
                }
            }
            screen.show(recovery);
        }
        if (!profile || !sockets_ready) {
            if (sockets_ready) socketExit();
            return 0;
        }
    }

    while (appletMainLoop()) {
    auto endpoint = startup_endpoint;
    startup_endpoint.reset();
    if (!endpoint) endpoint = connections::choose(screen, pad, *profile, [&] {
        bool loaded = profile_menu::load(screen, pad, *profile, kProfilePath);
        if (loaded) json = sw::json_parse(read_file(kProfilePath));
        return loaded;
    }, [&]() -> std::optional<connections::Entry> {
        if (!json) return {};
        return operator_menu::open(screen,pad,read_input,*profile,*json,kProfilePath);
    });
    if (!endpoint) break;
    sw::recover_profile(operator_menu::video_path);
    auto video_config = sw::json_parse(read_file(operator_menu::video_path));
    bool video_enabled = !video_config || video_config->bool_or("enabled", true);
    bool require_video = !video_config || video_config->bool_or("require_video", true);
    std::string video_url = video_config ? video_config->string_or("url", "") : "";
    if (video_url.empty()) video_url = "rtsp://" + endpoint->host + ":8554/robot";
    std::unique_ptr<sw::VideoReceiver> video;
    sw::VideoFrame video_frame;
    screen.reset_video(video_config && video_config->bool_or("link_graphs",false));
    if (video_enabled) video = std::make_unique<sw::VideoReceiver>(video_url);
    const std::string controls = "Deadman: " + (profile->deadman.empty() ? std::string("NONE") : profile->deadman)
        + "    /    L+R: connections    /    +: exit";
    notices.clear();
    std::map<std::uint32_t, std::string> action_names;
    sw::ClientConfig config;
    config.host = endpoint->host;
    config.port = endpoint->port;
    config.key = endpoint->key;
    config.name = "switch";

    sw::ClientEvents events;
    events.on_ack = [&](std::uint32_t id, const std::string& status, const std::string& reason) {
        note(action_names[id] + ": " + status + (reason.empty() ? "" : " (" + reason + ")"));
    };
    events.on_result = [&](std::uint32_t id, const std::string& status, const std::string& reason) {
        note(action_names[id] + " finished: " + status + (reason.empty() ? "" : " (" + reason + ")"));
    };
    events.on_log = [&](const std::string& text) { note(text); };

    sw::Client client(config, events);
    sw::Bindings bindings(*profile);
    double next_attempt = 0;
    std::string status = "not connected";
    bool quit = false;
    sw::ControlGate gate;
    bool session_recorded = false;
    sw::VideoDriveGuard video_guard;

    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtons(&pad) & HidNpadButton_Plus) { quit = true; break; }
        const u64 manager_chord = HidNpadButton_L | HidNpadButton_R;
        if ((padGetButtons(&pad) & manager_chord) == manager_chord) break;

        double now = now_seconds();

        if (!client.connected() && now >= next_attempt) {
            status = "connecting to " + config.host + ":" + std::to_string(config.port) + " ...";
            screen.show({"Connecting", "GATEWAY", {{endpoint->name, status}}, 0, {}, controls});
            std::string problem;
            gate.reset();
            action_names.clear();
            bindings = sw::Bindings(*profile);
            bool cancelled = false;
            double redraw = now + .15;
            auto cancel_connect = [&] {
                if (!appletMainLoop()) quit = true;
                padUpdate(&pad);
                auto held = padGetButtons(&pad);
                if (held & HidNpadButton_Plus) quit = true;
                cancelled = quit || (held & manager_chord) == manager_chord;
                double t = now_seconds();
                if (!cancelled && t >= redraw) {
                    screen.show({"Connecting", fmt("GATEWAY   /   %.1f s", t - now),
                                 {{endpoint->name, status}}, 0, {}, "L+R: cancel    /    +: exit"});
                    redraw = t + .15;
                }
                return cancelled;
            };
            if (client.connect(problem, cancel_connect)) {
                status = "connected";
                if (!session_recorded && json) {
                    std::string save_error;
                    if (!sw::remember_session(quick_start::path,
                            {endpoint->name, endpoint->host, endpoint->key, endpoint->port}, *json, save_error))
                        note("Quick start not saved: " + save_error);
                    session_recorded = true;
                }
            } else {
                if (cancelled) break;
                status = problem;
                next_attempt = now_seconds() + kReconnectEveryS;
            }
        }

        // connect() may block: sample the camera and controller again afterwards.
        padUpdate(&pad);
        if (video) video->snapshot(video_frame);
        now = now_seconds();
        bool video_live = video && sw::video_is_live(video_frame, now);
        sw::Output displayed;
        if (!client.connected()) video_guard.update(video_enabled && require_video, false, false);
        if (client.connected()) {
            auto input = read_input(pad);
            bool ready = gate.update(padIsConnected(&pad), input, *profile);
            sw::Output out;
            if (ready) out = bindings.update(input, now, client.state());
            else bindings.update({}, now, client.state());
            bool blocked = video_guard.update(video_enabled && require_video, video_live, out.deadman);
            client.drive(blocked ? 0 : out.vx, blocked ? 0 : out.wz,
                         !blocked && out.deadman, blocked ? std::vector<std::string>{} : out.held);
            displayed.vx = blocked ? 0 : out.vx;
            displayed.wz = blocked ? 0 : out.wz;
            displayed.deadman = !blocked && out.deadman;
            for (const sw::Request& request : out.requests) {
                std::uint32_t id = request.op == "start"
                                       ? client.start_long(request.name, request.confirmed)
                                       : client.action(request.name, "set", request.value);
                action_names[id] = request.name;
                if (action_names.size() > 256) action_names.erase(action_names.begin());
            }
            client.update();
            if (!client.connected()) {
                status = "connection lost, retrying";
                next_attempt = now + kReconnectEveryS;
                displayed = {};
            }
        }

        const sw::Json& state = client.state();
        auto rtt = client.rtt_ms(), gaps = client.udp_gaps();
        screen.sample_link(now,rtt,client.udp_silent() ? std::nullopt : gaps);
        std::string link = (rtt ? fmt("RTT %.0f ms", *rtt) : "RTT --") +
            (gaps ? fmt("   /   UDP gaps %.0f", *gaps) : "   /   UDP gaps --");
        std::string alert;
        if (client.connected()) {
            if (!padIsConnected(&pad)) alert = "Controller disconnected";
            else if (!gate.ready() || client.needs_neutral()) alert = "Center sticks and release buttons";
            else if (client.udp_silent()) alert = "Gateway receives no drive packets";
        }
        const auto& detail = alert.empty() ? status : alert;
        if (video) {
            double since_frame = video_frame.received_at > 0 ? (now - video_frame.received_at) * 1000 : -1;
            screen.draw(video_frame, fmt("switchy-op | %s | battery %.0f%%",
                client.connected() ? "CONNECTED" : "OFFLINE", state.number_or("battery", 0) * 100),
                {"CONTROL", fmt("Speed %.2f m/s | heading %.0f", state.number_or("speed", 0), state.number_or("heading", 0)),
                 fmt("Drive %+.0f%% | turn %+.0f%%", displayed.vx * 100, displayed.wz * 100),
                 fmt("Deadman: %s", displayed.deadman ? "ACTIVE" : "RELEASED / BLOCKED"),
                 fmt("Light %s | horn %s", state.bool_or("light", false) ? "ON" : "OFF", state.bool_or("horn", false) ? "ON" : "OFF"),
                 controls,
                 notices.empty() ? "" : notices.back()},
                {"VIDEO / LINK", fmt("Decoded: %.1f FPS", video_live ? video_frame.fps : 0),
                 fmt("Since decoded frame: %.0f ms", since_frame),
                 fmt("Frame interval: %.0f ms", video_frame.gap_ms),
                 fmt("Reconnects: %lu", video_frame.reconnects),
                 link, detail},
                state.bool_or("estop", false), video_guard.blocked(video_enabled && require_video), alert);
        } else {
            const bool online = client.connected();
            auto metric = [&](const char* key, const char* format, double factor = 1.0) {
                return online && state.find(key) ? fmt(format, state.number_or(key, 0) * factor) : "--";
            };
            auto indicator = [&](const char* key) {
                return !online || !state.find(key) ? "--" : state.bool_or(key, false) ? "ON" : "OFF";
            };
            screen.start();
            screen.telemetry(endpoint->name, online ? detail + "    /    " + link : status, online, state.bool_or("estop", false),
                displayed.deadman && alert.empty(),
                {{"SPEED", metric("speed", "%.2f m/s")}, {"HEADING", metric("heading", "%.0f")},
                 {"BATTERY", metric("battery", "%.0f%%", 100)},
                 {"LIGHT", indicator("light")}, {"HORN", indicator("horn")},
                 {"ARM", online ? state.string_or("arm", "--") : "--"}},
                {notices.begin(), notices.end()}, controls);
            screen.hud_panel();
            screen.finish();
        }
    }

    if (client.connected()) {
        client.stop_now();
    }
    client.close();
    if (quit) break;
    }
    socketExit();
    return 0;
}
