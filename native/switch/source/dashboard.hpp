#pragma once
#include <ft2build.h>
#include FT_FREETYPE_H
#include <algorithm>
#include <cstdint>
#include <map>
#include <deque>
#include <cmath>
#include <string>
#include <vector>

namespace ui {
using Color = std::uint32_t;
constexpr Color rgb(unsigned r, unsigned g, unsigned b) {
    return 0xff000000u | r | (g << 8) | (b << 16);
}
constexpr Color snow = rgb(255,255,255), black = rgb(24,24,26), alarm = rgb(176,0,32);
enum class Theme { Red, Night, Citrus };
struct Palette {
    const char* name;
    Color background, panel, line, fg, muted, accent, on_accent, focus, danger;
};
constexpr Palette palette(Theme theme) {
    switch (theme) {
    case Theme::Night:
        return {"Night", rgb(39,39,41), rgb(52,52,55), rgb(83,83,86), snow, rgb(195,195,200),
                rgb(64,234,222), black, rgb(38,67,70), rgb(255,128,134)};
    case Theme::Citrus:
        return {"Citrus", rgb(255,248,235), snow, rgb(235,213,181), rgb(50,35,27),
                rgb(105,83,64), rgb(255,161,22), black, rgb(255,226,164), alarm};
    default:
        return {"Red", rgb(245,245,245), snow, rgb(211,211,213), black, rgb(94,94,98),
                rgb(222,0,36), snow, rgb(222,0,36), alarm};
    }
}

struct Item { std::string name, detail; };
struct Action { std::string key, label; };
struct Page {
    std::string title, section;
    std::vector<Item> items;
    std::size_t focus;
    std::vector<Action> actions;
    std::string message;
    bool warning = false;

    std::string hit(int x, int y, std::size_t* selection) const {
        if (!actions.empty() && x >= 1000 && x < 1240 && y >= 12 && y < 72) return "-";
        if (!actions.empty() && title != "Interface" && x >= 790 && x < 990 && y >= 12 && y < 72) return "ZL";
        if (y < 151) return {};
        auto dy = unsigned(y - 151);
        if (x >= 850 && x < 1240 && dy % 69 < 58 && dy / 69 < actions.size())
            return actions[dy / 69].key;
        if (!selection || x < 40 || x >= 810) return {};
        auto first = focus / 5 * 5;
        auto index = first + dy / 86;
        if (dy / 86 < 5 && dy % 86 < 78 && index < items.size()) *selection = index;
        if (dy >= 450 && dy < 501 && items.size() > 5) {
            if (x < 400 && first) *selection = first - 5;
            if (x >= 450 && first + 5 < items.size()) *selection = first + 5;
        }
        return {};
    }
};

// Platform-independent drawing into a 1280x720 linear RGBA buffer.
class Dashboard {
    struct Glyph {
        int left, top, width, height, advance;
        std::vector<unsigned char> mask;
    };
    FT_Library library{};
    FT_Face face{};
    std::map<std::pair<int, unsigned>, Glyph> cache;
    const Glyph& glyph(int size, unsigned code) {
        auto key = std::make_pair(size, code);
        auto it = cache.find(key);
        if (it != cache.end()) return it->second;
        if (cache.size() >= 1024) cache.clear();
        FT_Set_Pixel_Sizes(face, 0, size);
        if (FT_Load_Char(face, code, FT_LOAD_RENDER | FT_LOAD_NO_BITMAP)) {
            static const Glyph empty{};
            return empty;
        }
        auto g = face->glyph;
        auto& b = g->bitmap;
        Glyph result{g->bitmap_left, g->bitmap_top, int(b.width), int(b.rows),
                     int(g->advance.x >> 6), {}};
        for (unsigned y = 0; y < b.rows && b.width; ++y) {
            auto row = b.buffer + int(y) * b.pitch;
            result.mask.insert(result.mask.end(), row, row + b.width);
        }
        return cache.emplace(key, std::move(result)).first->second;
    }
    static Color blend(Color bg, Color fg, unsigned alpha) {
        auto channel = [&](int shift) {
            return (((bg >> shift) & 255) * (255-alpha) + ((fg >> shift) & 255) * alpha) / 255;
        };
        return rgb(channel(0), channel(8), channel(16));
    }
protected:
    Theme theme = Theme::Red;
    Palette colors = palette(theme);
    Color* pixels_{};
    int stride_{};
    int offset = 0, page_offset = 0;
public:
    Dashboard() = default;
    Theme current_theme() const { return theme; }
    void next_theme() {
        theme = theme == Theme::Red ? Theme::Night : theme == Theme::Night ? Theme::Citrus : Theme::Red;
        colors = palette(theme);
    }
    Dashboard(const Dashboard&) = delete;
    ~Dashboard() { close_font(); }
    void close_font() {
        if (face) FT_Done_Face(face);
        if (library) FT_Done_FreeType(library);
        face = nullptr;
        library = nullptr;
        cache.clear();
    }
    bool font(const unsigned char* data, long bytes) {
        return !FT_Init_FreeType(&library) && !FT_New_Memory_Face(library, data, bytes, 0, &face);
    }
    void begin(Color* pixels, int stride) {
        pixels_ = pixels;
        stride_ = stride;
        rect(0, 0, 1280, 720, colors.background);
    }
    void rect(int x, int y, int w, int h, Color color) {
        x += offset;
        int left = std::max(x, 0), right = std::min(x+w, 1280);
        if (left >= right) return;
        for (int row = std::max(y, 0); row < std::min(y+h, 720); ++row)
            std::fill_n(pixels_ + row * stride_ + left, right-left, color);
    }
    void text(int x, int y, const std::string& value, Color color, int size = 19, int width = 1280) {
        x += offset;
        int end = std::min(1280, x + width);
        for (std::size_t i = 0; i < value.size();) {
            unsigned c = static_cast<unsigned char>(value[i++]);
            if (c >= 128) {
                int n = c < 192 || c >= 245 ? 0 : c < 224 ? 1 : c < 240 ? 2 : 3;
                c = n ? c & (63u >> n) : '?';
                while (n--) {
                    if (i == value.size() || (value[i] & 192) != 128) { c = '?'; break; }
                    c = (c << 6) | (value[i++] & 63);
                }
            }
            const auto& g = glyph(size, c);
            if (x + g.advance > end) break;
            for (int j = 0; j < g.height; ++j) {
                int py = y + size - g.top + j;
                if (py < 0 || py >= 720) continue;
                for (int k = 0; k < g.width; ++k) {
                    int px = x + g.left + k;
                    if (px < 0 || px >= end) continue;
                    auto& p = pixels_[py * stride_ + px];
                    p = blend(p, color, g.mask[j * g.width + k]);
                }
            }
            x += g.advance;
        }
    }
    void box(int x, int y, int w, int h, int r, Color color) {
        rect(x, y+r, w, h-2*r, color);
        for (int i = 0; i < r; ++i) {
            double dy = r-i-0.5;
            int inset = r-int(std::sqrt(r*r-dy*dy)+0.5);
            rect(x+inset, y+i, w-2*inset, 1, color);
            rect(x+inset, y+h-1-i, w-2*inset, 1, color);
        }
    }
    void header(const std::string& title, const std::string& status, Color color) {
        const auto& c = colors;
        bool citrus = theme == Theme::Citrus;
        if (citrus) rect(0, 0, 1280, 84, c.accent);
        else rect(40, 82, 1200, 2, c.line);
        // Robot mark with an antenna and a pair of eyes.
        auto body = citrus ? c.fg : c.accent;
        rect(61, 20, 4, 12, body);
        box(58, 15, 10, 10, 5, body);
        box(40, 29, 46, 32, 10, body);
        for (int x : {51, 68}) box(x, 38, 7, 13, 3, citrus ? c.accent : c.on_accent);
        text(101, 16, "switchy-op", c.fg, 30);
        rect(290, 25, 2, 34, citrus ? c.fg : c.line);
        text(324, 14, title, c.fg, 32, status.empty() ? 455 : 650);
        if (!status.empty()) text(984, 26, status, color, 19, 260);
    }
    static double ease(double t) {
        t = std::clamp(t, 0.0, 1.0);
        return t*t*(3-2*t);
    }
    void splash(double t) {
        const auto& c = colors;
        double rise = ease(t/.42);
        int y = 273 + int(138*(1-rise) - 12*std::sin(rise*3.14159));
        int w = 46 + int(114*rise);
        for (int i = 0; i < 3; ++i) {
            double phase = std::clamp((t-.18-i*.10)/.60, 0.0, 1.0);
            int r = int(96+phase*225);
            auto ring = blend(c.background, c.accent, unsigned(65*(1-phase)));
            box(640-r,y-r,2*r,2*r,r,ring);
            box(643-r,y+3-r,2*r-6,2*r-6,r-3,c.background);
        }
        int stem = int(36*ease((t-.23)/.17));
        rect(634,y-48-stem,12,stem+10,c.accent);
        box(623,y-68-stem,34,34,17,c.accent);
        box(640-w/2,y-54,w,108,22,c.accent);
        int eye = int(5+35*ease((t-.25)/.14)*(1-std::max(0.0,1-std::abs(t-.61)/.055)));
        for (int sign : {-1,1})
            box(628+sign*w/5,y-eye/2,24,eye,std::min(12,eye/2),c.on_accent);
        if (t > .30) {
            int ty = 373+int(35*(1-ease((t-.30)/.18)));
            text(496,ty,"switchy-op",blend(c.background,c.fg,unsigned(255*ease((t-.30)/.18))),54);
            box(504,ty+89,272,6,3,c.line);
            int length = int(272*ease((t-.3)/.65));
            if (length >= 6) box(504,ty+89,length,6,3,c.accent);
        }
    }
    void page(const Page& p, double transition = 1, double focus = 1,
              const std::string& pressed = "", double press = 1) {
        const auto& c = colors;
        bool red = theme == Theme::Red, night = theme == Theme::Night;
        header(p.title, "", c.fg);
        if (!p.actions.empty()) {
            if (p.title != "Interface") {
                box(790,17,200,50,25,c.panel);
                text(805,27,"ZL",c.fg,18);
                for (int i = 0; i < 3; ++i) {
                    rect(842,32+10*i,24,2,c.fg);
                    box(845+(i==1?11:0),29+10*i,8,8,4,c.fg);
                }
                text(875,26,"Settings",c.fg,21);
            }
            box(1000, 17, 240, 50, 25, c.panel);
            box(1013, 26, 32, 32, 16, c.fg);
            rect(1021, 40, 16, 4, c.panel);
            text(1058, 26, std::string("Theme: ") + c.name, c.fg, 21, 174);
        }
        page_offset = offset = int(32*(1-ease(transition)));
        auto emphasis = night ? c.accent : c.fg;
        text(42, 105, p.section, emphasis, 21, 655);
        auto first = p.focus / 5 * 5;
        if (p.items.size() > 5)
            text(712, 105, std::to_string(p.focus+1)+" / "+std::to_string(p.items.size()), c.muted);
        for (auto i = first; i < std::min(first+5, p.items.size()); ++i) {
            int y = 151 + int(i-first)*86;
            bool active = i == p.focus;
            int glow = active ? int(4*std::sin(3.14159*ease(focus))) : 0;
            if (glow) box(40-glow, y-glow, 770+2*glow, 78+2*glow,
                          (red || night ? 6 : 24)+glow, blend(c.background,c.accent,118));
            auto fg = active ? (red ? snow : emphasis) : c.fg;
            if (night) {
                if (active) {
                    box(40,y,770,78,6,c.accent);
                    box(44,y+4,762,70,3,c.focus);
                } else rect(40,y+77,770,1,c.line);
            } else {
                box(40,y,770,78,red ? 5 : 24,active ? c.focus : c.panel);
            }
            int x = red || night ? 68 : 126;
            if (!red && !night) {
                box(56,y+12,54,54,18,active ? c.accent : c.background);
                text(70,y+22,(i < 9 ? "0" : "") + std::to_string(i+1),c.fg,21);
            }
            if (active) x += int(12*std::sin(3.14159*ease(focus)));
            auto& item = p.items[i];
            text(x, y+(item.detail.empty()?22:7), item.name, fg, 25, 745-x);
            text(x, y+41, item.detail, active && red ? snow : c.muted, 19, 745-x);
            if (active) for (int j = -10; j <= 10; ++j)
                rect(780-std::abs(j), y+39+j, 6, 1, fg);
        }
        text(855, 105, "CONTROLS", c.muted, 21);
        int y = 151;
        for (auto& a : p.actions) {
            bool primary = y == 151;
            auto key = primary ? (p.warning ? c.danger : c.accent) : c.fg;
            if (night) rect(850,y+57,390,1,c.line);
            else box(850,y,390,58,red ? 5 : 29, c.panel);
            int pulse = a.key == pressed ? int(6*(1-ease(press))) : 0;
            if (pulse) box(864-pulse,y+8-pulse,42+2*pulse,42+2*pulse,21+pulse,c.accent);
            box(864,y+8,42,42,21,key);
            text(a.key.size()>1 ? 872 : 877,y+13,a.key,primary ? (p.warning ? c.background : c.on_accent) : c.panel,a.key.size()>1 ? 18 : 22);
            auto fg = primary && p.warning ? c.danger : c.fg;
            if (a.key == "X" && a.label == "Add gateway") {
                rect(927,y+27,22,4,fg); rect(936,y+18,4,22,fg);
                text(964,y+14,"Add",fg,22);
            } else if (a.key == "Y" && a.label == "Delete gateway") {
                rect(928,y+23,18,18,fg); rect(925,y+18,24,3,fg); rect(933,y+14,8,4,fg);
                for (int i : {933,939}) rect(i,y+26,2,12,c.panel);
                text(964,y+14,"Delete",fg,22);
            } else if (a.key == "L" && a.label == "Wi-Fi profiles") {
                for (int r : {13,9,5}) for (int j = -r; j <= r; ++j)
                    rect(938+j,y+36-int(std::sqrt(r*r-j*j)),2,2,fg);
                box(936,y+35,5,5,2,fg);
                text(964,y+14,"Profiles",fg,22);
            } else text(925,y+14,a.label,fg,22,305);
            y += 69;
        }
        rect(40, 601, 1200, 2, c.line);
        if (p.items.size() > 5) {
            if (first) text(42, 614, "< Previous page", emphasis);
            if (first+5 < p.items.size()) text(625, 614, "Next page >", emphasis);
        }
        text(42, 657, p.message, p.warning ? c.danger : c.muted, 21, 1196);
        offset = 0;
    }
    void link_panel(const std::deque<double>& latency, const std::deque<double>& gaps, int y) {
        auto plot = [&](int x, const std::string& title, const auto& samples, double minimum) {
            double top = minimum;
            for (double value : samples) top = std::max(top, std::ceil(value));
            rect(x,y,590,172,colors.panel);
            text(x+16,y+7,title,colors.fg,19);
            text(x+16,y+38,"60 s   /   0 - " + std::to_string(int(std::min(top,1e9))),
                 colors.muted,16,300);
            std::string current = samples.empty() || samples.back() < 0 ?
                "--" : std::to_string(int(std::min(samples.back()+.5,1e9)));
            text(x+450,y+9,current,colors.fg,25,130);
            for (int j = 0; j <= 4; ++j) rect(x+18,y+68+j*22,552,1,colors.line);
            for (std::size_t i = 0; i < samples.size(); ++i) {
                if (samples[i] < 0) continue;
                int h = std::max(2, int(88*samples[i]/top));
                rect(x+18+int((120-samples.size()+i)*552/120),y+157-h,3,h,colors.accent);
            }
        };
        plot(40,"TCP round trip   /   ms",latency,100);
        plot(650,"UDP gaps   /   sample",gaps,5);
    }
    void telemetry(const std::string& name, const std::string& status, bool connected,
                   bool estop, bool driving, const std::vector<Item>& metrics,
                   const std::vector<std::string>& log, const std::string& controls) {
        const auto& c = colors;
        header(name, connected ? "LINK  /  CONNECTED" : "LINK  /  OFFLINE", c.fg);
        bool warning = estop || !connected;
        auto fill = warning ? alarm : driving ? c.fg : c.panel;
        auto fg = warning ? snow : driving ? c.background : c.fg;
        int radius = theme == Theme::Citrus ? 22 : 5;
        box(40, 105, 1200, 60, radius, fill);
        box(62, 126, 18, 18, 9, warning ? snow : driving && theme == Theme::Night ? black : c.accent);
        text(98, 118, estop ? "EMERGENCY STOP" : !connected ? "OFFLINE" :
             driving ? "DEADMAN ACTIVE" : "STANDBY", fg, 24);
        text(390, 122, status, fg, 19, 826);
        for (int i = 0; i < int(metrics.size()) && i < 6; ++i) {
            int x = 40 + i%3*406, y = 184 + i/3*116;
            box(x, y, 388, 102, radius, c.panel);
            box(x+20, y+15, 6, 17, 3, c.accent);
            text(x+36, y+10, metrics[i].name, c.muted);
            text(x+20, y+40, metrics[i].detail, c.fg, 33, 350);
        }
        text(40, 425, "SESSION LOG", c.fg);
        int y = 461;
        for (auto& s : log) { text(40, y, s, c.muted, 18, 1190); y += 26; }
        rect(40, 635, 1200, 2, c.line);
        text(40, 655, controls, c.fg, 21, 1190);
    }
};
inline Page tools_page(std::size_t row) {
    return {"Tools","OFFLINE WORKSPACE",
            {{"Nearby robots","Discover local gateways"},{"Button mapping","Edit the current profile"},
             {"Video & link","Camera, RTSP and graphs"},{"Controller test","Sticks, buttons and actions"}},
             row,{{"A","Open"},{"B","Back"}},"No robot session is active."};
}
} // namespace ui
