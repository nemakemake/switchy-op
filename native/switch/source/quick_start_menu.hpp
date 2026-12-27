#pragma once
#include "dashboard.hpp"
#include <switch.h>
#include "quick_start.hpp"

namespace quick_start {
constexpr const char* path = "sdmc:/switch/switchy-op/last-session.json";
enum class Choice { Resume, Manager, Exit };

template<class Screen>
Choice choose(Screen& screen, PadState& pad, const sw::LastSession& session) {
    bool released = false;
    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 held = padGetButtons(&pad), down = padGetButtonsDown(&pad);
        down = screen.menu_input(down, released);
        if (!released) released = held == 0;
        if (down & HidNpadButton_Plus) return Choice::Exit;
        if (down & HidNpadButton_B) return Choice::Manager;
        if (down & HidNpadButton_A) return Choice::Resume;
        const auto& p = session.profile;
        screen.show({"Quick start", "LAST SUCCESSFUL SESSION",
            {{session.endpoint.name, session.endpoint.host + ":" + std::to_string(session.endpoint.port)},
             {"Drive axes", "Forward: " + p.forward.axis + "    /    Turn: " + p.turn.axis},
             {"Deadman", p.deadman.empty() ? "NONE" : p.deadman},
             {"Actions", std::to_string(p.actions.size())}}, 0,
            {{"A", "Resume session"}, {"B", "Connections"}, {"+", "Exit"}},
            "Release all buttons after connecting, then press the deadman to drive."});
    }
    return Choice::Exit;
}
} // namespace quick_start
