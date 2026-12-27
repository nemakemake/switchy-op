// Pass a local font path and optionally an output prefix for PPM previews.
#include "../switch/source/preferences.hpp"
#include "../core/operator_tools.hpp"
#include <cassert>
#include <fstream>
#include <iterator>
#include <filesystem>
#include <chrono>

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::ifstream input(argv[1], std::ios::binary);
    std::vector<unsigned char> data(std::istreambuf_iterator<char>(input), {});
    ui::Dashboard screen;
    if (data.empty() || !screen.font(data.data(), data.size())) return 1;
    constexpr int stride = 1312;
    std::vector<ui::Color> pixels(stride * 720);
    auto check = [&](std::string suffix) {
        std::ofstream out;
        if (argc > 2) {
            out.open(std::string(argv[2]) + "-" + ui::palette(screen.current_theme()).name + suffix + ".ppm", std::ios::binary);
            out << "P6\n1280 720\n255\n";
        }
        for (int y = 0; y < 720; ++y) {
            for (int x = 0; x < stride; ++x) {
                auto p = pixels[y*stride+x];
                if (x >= 1280) assert(!p);
                else if (argc > 2) for (int shift : {0, 8, 16}) out.put(char(p >> shift));
            }
        }
    };
    namespace fs = std::filesystem;
    auto tmp = fs::temp_directory_path() / ("switchy-ui-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(tmp)) return 1;
    auto file = (tmp / "ui.json").string();
    for (auto theme : {ui::Theme::Red, ui::Theme::Night, ui::Theme::Citrus}) {
        assert(screen.current_theme() == theme);
        auto c = ui::palette(theme);
        screen.begin(pixels.data(), stride);
        ui::Page menu{"Connections", "GATEWAYS    /    D-pad or left stick to select",
            {{"Simulator", "127.0.0.1:7000"}, {"Lunokhod", "192.168.1.24:7000"},
             {"Gazebo", "192.168.1.42:7000"}}, 1,
            {{"A", "Connect"}, {"X", "Add gateway"}, {"R", "Edit gateway"},
             {"Y", "Delete gateway"}, {"L", "Wi-Fi profiles"}, {"ZR", "Tools"}}, "+: exit    /    Saved."};
        screen.page(menu);
        assert(pixels[270*stride+50] == c.focus);
        assert(menu.hit(1100, 40, nullptr) == "-");
        assert(menu.hit(851, 42, nullptr) == "ZL");
        assert(menu.hit(860, 509, nullptr) == "ZR");
        check("-menu");
        screen.begin(pixels.data(), stride);
        screen.page(ui::tools_page(1));
        check("-tools");
        ui::Preferences prefs{theme, false, false, true, false};
        std::string error;
        assert(prefs.save(file, error));
        ui::Preferences restored;
        restored.load(file);
        assert(restored.theme == theme && !restored.motion && !restored.sound &&
               restored.rumble && !restored.splash);
        screen.begin(pixels.data(), stride);
        screen.page(restored.page(3));
        check("-settings");
        screen.begin(pixels.data(), stride);
        screen.splash(.55);
        check("-logo");
        if (argc > 3 && theme == ui::Theme::Red) {
            for (int i = 0; i < 80; ++i) {
                screen.begin(pixels.data(), stride);
                if (i < 29) screen.splash(i / 28.0);
                else if (i < 54) {
                    menu.focus = i < 40 ? 0 : 1;
                    screen.page(menu, (i-29)/4., (i-40)/5.);
                } else screen.page(restored.page(3), (i-54)/4., (i-54)/5., "A", (i-66)/5.);
                check("-frame" + std::to_string(100+i));
            }
        }
        screen.begin(pixels.data(), stride);
        menu.items.resize(32, {"Робот", std::string(500, 'W')});
        menu.focus = 31;
        std::size_t selection = 31;
        assert(menu.hit(860, 155, &selection) == "A");
        assert(menu.hit(860, 213, &selection).empty());
        menu.hit(70, 160, &selection);
        assert(selection == 30);
        menu.hit(80, 622, &selection);
        assert(selection == 25);
        menu.focus = 25;
        menu.hit(670, 622, &selection);
        assert(selection == 30);
        menu.focus = 31;
        screen.page(menu);
        assert(pixels[270*stride+50] == c.focus);
        assert(pixels[180*stride+50] != c.focus);
        check("-scroll");
        screen.begin(pixels.data(), stride);
        screen.telemetry("Lunokhod", "connected", true, false, true,
            {{"SPEED", "0.68 m/s"}, {"HEADING", "132"}, {"BATTERY", "87%"},
             {"LIGHT", "ON"}, {"HORN", "OFF"}, {"ARM", "home"}},
            {"Connected to gateway", "light: accepted"}, "Deadman: zr    /    L+R: connections    /    +: exit");
        assert(pixels[135*stride+50] == c.fg);
        check("-hud");
        sw::LinkHistory history;
        int gaps = 0;
        for (int i = 0; i < 145; ++i) {
            gaps += (i % 23 == 0 ? 3 : 0);
            history.sample(i*.5, 28 + 9*std::sin(i*.28) + (i%23 == 0 ? 60 : 0), gaps);
        }
        assert(history.latency.size() == 120 && history.missing.size() == 120);
        assert(history.missing[113] == 3 && history.missing.back() == 0);
        screen.rect(40,417,1200,211,c.background);
        screen.link_panel(history.latency,history.missing,438);
        check("-graphs");
        history.sample(75, {}, {});
        history.sample(76, 25, 0);
        assert(history.missing.back() < 0 && history.latency.back() == 25);
        screen.begin(pixels.data(), stride);
        screen.telemetry("Simulator", "connected", true, true, true, {}, {}, "");
        assert(pixels[135*stride+50] == ui::alarm);
        screen.next_theme();
    }
    std::string problem;
    sw::Profile profile;
    profile.deadman = "zr";
    sw::ActionBinding button;
    button.name = "horn";
    button.button = sw::chord({"b","r"});
    profile.actions.push_back(button);
    assert(sw::valid_assignments(profile,problem));
    for (auto combo : {"l+r", "r+l", "plus", "zr", "zr+x"}) {
        profile.actions[0].button = combo;
        assert(!sw::valid_assignments(profile,problem));
    }
    assert(sw::valid_rtsp("") && sw::valid_rtsp("rtsp://192.168.1.1:8554/robot"));
    for (auto url : {"file:///test","rtsp:///","rtsp://:9000","rtsp://host:65536","rtsp://a b"})
        assert(!sw::valid_rtsp(url));
    std::ofstream(file) << "{broken";
    ui::Preferences fallback;
    fallback.load(file);
    assert(fallback.theme == ui::Theme::Red && fallback.sound);
    fs::remove_all(tmp);
    assert(screen.current_theme() == ui::Theme::Red);
}
