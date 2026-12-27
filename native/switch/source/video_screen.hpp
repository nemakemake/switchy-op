#pragma once
#include <switch.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <string>
#include "video.hpp"

#include "operator_tools.hpp"
#include "preferences.hpp"
#include "feedback.hpp"

class Screen : public ui::Dashboard {
public:
    explicit Screen(PadState& controller) : pad(controller) {
        prefs.load(path);
        theme = prefs.theme;
        colors = ui::palette(theme);
        service_ = R_SUCCEEDED(plInitialize(PlServiceType_User));
        PlFontData data{};
        if (!service_ || R_FAILED(plGetSharedFontByType(&data, PlSharedFontType_Standard)) ||
            !font(static_cast<const unsigned char*>(data.address), data.size)) return;
        if (R_FAILED(framebufferCreate(&fb_, nwindowGetDefault(), 1280, 720,
                                       PIXEL_FORMAT_RGBA_8888, 2))) return;
        if (R_FAILED(framebufferMakeLinear(&fb_))) { framebufferClose(&fb_); return; }
        ready_ = true;
        hidInitializeTouchScreen();
    }
    ~Screen() {
        if (ready_) framebufferClose(&fb_);
        close_font();
        if (service_) plExit();
    }
    bool ready() const { return ready_; }
    void start() {
        u32 stride;
        auto pixels = static_cast<ui::Color*>(framebufferBegin(&fb_, &stride));
        begin(pixels, stride / 4);
    }
    void finish() { framebufferEnd(&fb_); }
    bool startup() {
        if (!prefs.splash) return true;
        double began = sw::video_now();
        while (appletMainLoop()) {
            padUpdate(&pad);
            if (padGetButtonsDown(&pad) & HidNpadButton_Plus) return false;
            HidTouchScreenState state{};
            hidGetTouchScreenStates(&state, 1);
            touching_ = state.count != 0;
            double elapsed = sw::video_now() - began;
            if (touching_ || padGetButtonsDown(&pad) || elapsed >= (prefs.motion ? 1.15 : .35))
                return true;
            start();
            splash(prefs.motion ? elapsed / 1.15 : 1);
            finish();
        }
        return false;
    }
    void show(const ui::Page& view) {
        auto next = settings ? prefs.page(setting) : view;
        if (!save_error.empty() && (settings || pressed == "-")) next.message = save_error;
        double now = sw::video_now();
        if (menu_.title != next.title || menu_.section != next.section) {
            entered = now;
            pressed.clear();
        }
        if (menu_.focus != next.focus) moved = now;
        menu_ = std::move(next);
        start();
        page(menu_, prefs.motion && !menu_.actions.empty() ? (now-entered)/.16 : 1,
             prefs.motion ? (now-moved)/.19 : 1, pressed, prefs.motion ? (now-pushed)/.18 : 1);
        finish();
    }
    // Consume every event inside settings, including the press that closes it.
    u64 menu_input(u64 buttons, bool enabled, std::size_t* selection = nullptr) {
        HidTouchScreenState state{};
        hidGetTouchScreenStates(&state, 1);
        bool tap = state.count == 1 && !touching_;
        touching_ = state.count > 0;
        if (!enabled) return 0;
        if (settings) selection = &setting;
        std::string key;
        auto previous = selection ? *selection : 0;
        if (tap && !buttons) {
            auto& point = state.touches[0];
            int x = point.x;
            if (point.y >= 151) x -= page_offset;
            key = menu_.hit(x, point.y, selection);
        }
        static constexpr struct { const char* name; u64 mask; } keys[] = {
            {"A",HidNpadButton_A}, {"B",HidNpadButton_B}, {"X",HidNpadButton_X},
            {"Y",HidNpadButton_Y}, {"L",HidNpadButton_L}, {"R",HidNpadButton_R},
            {"+",HidNpadButton_Plus}, {"-",HidNpadButton_Minus}, {"ZL",HidNpadButton_ZL}, {"ZR",HidNpadButton_ZR}};
        for (auto k : keys) {
            if (key == k.name) buttons = k.mask;
            if (buttons == k.mask) key = k.name;
        }
        if (!buttons && (!selection || previous == *selection)) return 0;
        pressed = key;
        pushed = sw::video_now();
        if (key == "-") {
            next_theme();
            persist();
            buttons = 0;
        } else if (key == "ZL") {
            settings = !settings;
            buttons = 0;
        } else if (settings) {
            if (buttons & (HidNpadButton_B | HidNpadButton_Plus)) settings = false;
            else if (buttons & (HidNpadButton_Up | HidNpadButton_StickLUp)) setting = (setting+4)%5;
            else if (buttons & (HidNpadButton_Down | HidNpadButton_StickLDown)) setting = (setting+1)%5;
            else if (key == "A") {
                switch (setting) {
                    case 0: next_theme(); break;
                    case 1: prefs.motion = !prefs.motion; break;
                    case 2: prefs.sound = !prefs.sound; break;
                    case 3: prefs.rumble = !prefs.rumble; break;
                    case 4: prefs.splash = !prefs.splash; break;
                }
                persist();
            }
            buttons = 0;
        }
        feedback.play(pad, prefs.sound, prefs.rumble);
        return buttons;
    }
    void sample_link(double now, std::optional<double> rtt, std::optional<double> gaps) {
        history.sample(now,rtt,gaps);
    }
    void hud_panel() {
        HidTouchScreenState state{};
        hidGetTouchScreenStates(&state,1);
        if (!touching_ && state.count == 1 && state.touches[0].y >= 642 &&
            state.touches[0].x >= 930) mode = mode == Panel::Link ? Panel::Data : Panel::Link;
        touching_ = state.count != 0;
        if (mode == Panel::Link) {
            rect(40,417,1200,211,colors.background);
            link_panel(history.latency,history.missing,438);
        }
        box(930,648,310,56,12,colors.panel);
        text(951,661,mode == Panel::Link ? "Touch: session log" : "Touch: link graphs",highlight(),20);
    }
    void reset_video(bool link_graphs) {
        history = {};
        mode = link_graphs ? Panel::Link : Panel::Data;
        fps_.clear();
        gaps_.clear();
        next_sample_ = 0;
        full_ = false;
        touching_ = true;
    }
    void draw(const sw::VideoFrame& frame, const std::string& title,
              const std::vector<std::string>& left, const std::vector<std::string>& right,
              bool estop, bool blocked, const std::string& alert) {
        if (!ready_) return;
        HidTouchScreenState touch{};
        hidGetTouchScreenStates(&touch, 1);
        bool down = touch.count > 0;
        if (down && !touching_ && touch.touches[0].y > 670) {
            if (touch.touches[0].x < 640) {
                mode = mode == Panel::Data ? Panel::Link : mode == Panel::Link ? Panel::Video : Panel::Data;
                full_ = false;
            }
            else full_ = !full_;
        }
        touching_ = down;
        double now = sw::video_now();
        bool live = sw::video_is_live(frame, now);
        if (now >= next_sample_) {
            fps_.push_back(live ? frame.fps : 0);
            gaps_.push_back(live ? frame.gap_ms : 1000);
            if (fps_.size() > 240) { fps_.pop_front(); gaps_.pop_front(); }
            next_sample_ = now + .25;
        }
        start();
        text(24, 6, title, colors.fg, 24);
        int area_height = full_ ? 610 : 430;
        if (!frame.rgba.empty()) {
            double scale = std::min(1232.0 / frame.width, double(area_height) / frame.height);
            int w = int(frame.width * scale), h = int(frame.height * scale);
            int x0 = (1280 - w) / 2, y0 = 44 + (area_height - h) / 2;
            for (int y = 0; y < h; ++y) {
                const auto* row = frame.rgba.data() + int(y / scale) * frame.width * 4;
                for (int x = 0; x < w; ++x) {
                    u32 color;
                    std::memcpy(&color, row + int(x / scale) * 4, 4);
                    pixels_[(y0 + y) * stride_ + x0 + x] = color;
                }
            }
        }
        // A stale frame is never presented with an apparently live status.
        std::string label = live ? "LIVE" : frame.received_at ? "VIDEO LOST" : "NO VIDEO";
        if (!live && frame.received_at)
            label += " | last decoded " + std::to_string(int(std::max(0.0, now - frame.received_at))) + "s ago";
        rect(24, 48, 1232, 30, colors.background);
        text(32, 50, label + " | " + frame.status, live ? colors.fg : colors.danger);
        if (estop || blocked || !alert.empty()) {
            rect(24, 80, 1232, 30, RGBA8_MAXALPHA(100, 15, 20));
            text(32, 82, estop ? "EMERGENCY STOP ACTIVE" : !alert.empty() ? alert :
                 "DRIVE BLOCKED: waiting for live video / release deadman", ui::snow);
        }
        if (!full_) {
            rect(24, 486, 606, 172, colors.panel);
            rect(650, 486, 606, 172, colors.panel);
            if (mode == Panel::Link) {
                link_panel(history.latency, history.missing, 486);
            } else if (mode == Panel::Video) {
                text(36, 494, "Decoded FPS | 60 seconds | 0..30", colors.fg);
                text(662, 494, "Frame interval ms | 0..1000", colors.fg);
                graph(fps_, 36, 526, 580, 116, 30);
                graph(gaps_, 662, 526, 580, 116, 1000);
            } else {
                for (size_t i = 0; i < left.size() && i < 7; ++i) text(36, 494 + i * 22, left[i], i ? colors.fg : highlight(), 17, 580);
                for (size_t i = 0; i < right.size() && i < 7; ++i) text(662, 494 + i * 22, right[i], i ? colors.fg : highlight(), 17, 580);
            }
        }
        rect(24, 670, 606, 48, colors.panel);
        rect(650, 670, 606, 48, colors.panel);
        text(44, 680, mode == Panel::Link ? "Touch: video graphs" :
             mode == Panel::Video ? "Touch: telemetry" : "Touch: link graphs", highlight());
        text(670, 680, full_ ? "Touch: restore panels" : "Touch: fullscreen", highlight());
        framebufferEnd(&fb_);
    }
private:
    ui::Color highlight() const {
        return theme == ui::Theme::Citrus ? ui::rgb(154, 76, 0) : colors.accent;
    }
    void graph(const std::deque<double>& samples, int x, int y, int w, int h, double maximum) {
        rect(x, y + h, w, 1, colors.fg);
        for (size_t i = 0; i < samples.size(); ++i) {
            int height = int(std::clamp(samples[i] / maximum, 0.0, 1.0) * h);
            rect(x + int(i * w / 240), y + h - height, 2, std::max(1, height), highlight());
        }
    }
    static constexpr const char* path = "sdmc:/switch/switchy-op/ui.json";
    PadState& pad;
    ui::Preferences prefs;
    MenuFeedback feedback;
    bool settings = false;
    std::size_t setting = 0;
    double entered = 0, moved = 0, pushed = 0;
    std::string pressed, save_error;
    void persist() {
        prefs.theme = theme;
        prefs.save(path, save_error);
    }
    ui::Page menu_{};
    Framebuffer fb_{};
    bool service_ = false;
    enum class Panel { Data, Link, Video };
    Panel mode = Panel::Data;
    sw::LinkHistory history;
    bool ready_ = false, touching_ = false, full_ = false;

    double next_sample_ = 0;
    std::deque<double> fps_, gaps_;
};
