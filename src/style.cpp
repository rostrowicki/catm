#include "style.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

#include "util.hpp"

namespace catm {

Color Color::rgb(uint32_t hex, int fb16) {
    Color c;
    c.kind = Kind::Rgb;
    c.r = static_cast<uint8_t>((hex >> 16) & 0xFF);
    c.g = static_cast<uint8_t>((hex >> 8) & 0xFF);
    c.b = static_cast<uint8_t>(hex & 0xFF);
    c.fallback16 = static_cast<int8_t>(fb16);
    return c;
}

Color Color::ansi(int n) {
    Color c;
    c.kind = Kind::Ansi;
    c.idx = static_cast<uint8_t>(n);
    return c;
}

namespace {

struct Rgb {
    int r, g, b;
};

constexpr std::array<Rgb, 16> kAnsiRgb = {{
    {0, 0, 0},      {205, 49, 49},  {13, 188, 121},  {229, 229, 16},  {36, 114, 200}, {188, 63, 188},
    {17, 168, 205}, {229, 229, 229}, {102, 102, 102}, {241, 76, 76},   {35, 209, 139}, {245, 245, 67},
    {59, 142, 234}, {214, 112, 214}, {41, 184, 219},  {255, 255, 255},
}};

constexpr const char* kAnsiNames[8] = {"black", "red", "green", "yellow", "blue", "magenta", "cyan", "white"};

Rgb idxToRgb(int i) {
    if (i < 16) return kAnsiRgb[static_cast<size_t>(i)];
    if (i >= 232) {
        int v = 8 + (i - 232) * 10;
        return {v, v, v};
    }
    i -= 16;
    constexpr int lv[6] = {0, 95, 135, 175, 215, 255};
    return {lv[i / 36], lv[(i / 6) % 6], lv[i % 6]};
}

Rgb toRgb(const Color& c) {
    if (c.kind == Color::Kind::Rgb) return {c.r, c.g, c.b};
    return idxToRgb(c.idx);
}

int dist2(Rgb a, Rgb b) {
    return (a.r - b.r) * (a.r - b.r) + (a.g - b.g) * (a.g - b.g) + (a.b - b.b) * (a.b - b.b);
}

int nearest16(Rgb c) {
    int best = 0, bestD = 1 << 30;
    for (int i = 0; i < 16; ++i) {
        int d = dist2(c, kAnsiRgb[static_cast<size_t>(i)]);
        if (d < bestD) {
            bestD = d;
            best = i;
        }
    }
    return best;
}

int nearest256(Rgb c) {
    constexpr int lv[6] = {0, 95, 135, 175, 215, 255};
    auto level = [&](int v) {
        int best = 0;
        for (int i = 1; i < 6; ++i) {
            if (std::abs(lv[i] - v) < std::abs(lv[best] - v)) best = i;
        }
        return best;
    };
    int ri = level(c.r), gi = level(c.g), bi = level(c.b);
    int cube = 16 + 36 * ri + 6 * gi + bi;
    int avg = (c.r + c.g + c.b) / 3;
    int gi2 = std::clamp((avg - 8 + 5) / 10, 0, 23);
    int grey = 232 + gi2;
    return dist2(c, idxToRgb(grey)) < dist2(c, idxToRgb(cube)) ? grey : cube;
}

void appendColor(std::string& out, const Color& c, bool background, ColorDepth depth) {
    if (c.isNone()) return;
    if (!out.empty()) out += ';';
    auto ansi16 = [&](int n) {
        if (n < 8) out += std::to_string((background ? 40 : 30) + n);
        else out += std::to_string((background ? 100 : 90) + (n - 8));
    };
    if (c.kind == Color::Kind::Ansi) {
        if (depth == ColorDepth::Ansi16 || depth == ColorDepth::Ansi256 || depth == ColorDepth::TrueColor) ansi16(c.idx);
        return;
    }
    if (depth == ColorDepth::Ansi16) {
        if (c.kind == Color::Kind::Rgb && c.fallback16 >= 0) ansi16(c.fallback16);
        else ansi16(nearest16(toRgb(c)));
        return;
    }
    const char* lead = background ? "48;" : "38;";
    if (c.kind == Color::Kind::Idx) {
        out += lead;
        out += "5;" + std::to_string(c.idx);
    } else if (depth == ColorDepth::TrueColor) {
        out += lead;
        out += "2;" + std::to_string(c.r) + ";" + std::to_string(c.g) + ";" + std::to_string(c.b);
    } else {
        out += lead;
        out += "5;" + std::to_string(nearest256({c.r, c.g, c.b}));
    }
}

}  // namespace

bool parseColor(std::string_view text, Color& out) {
    text = trim(text);
    if (text.empty()) return false;
    if (text[0] == '#') {
        if (text.size() != 7) return false;
        uint32_t v = 0;
        for (size_t i = 1; i < 7; ++i) {
            char ch = text[i];
            int d;
            if (ch >= '0' && ch <= '9') d = ch - '0';
            else if (ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
            else if (ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
            else return false;
            v = v * 16 + static_cast<uint32_t>(d);
        }
        out = Color::rgb(v);
        return true;
    }
    if (text[0] >= '0' && text[0] <= '9') {
        int n = 0;
        for (char ch : text) {
            if (ch < '0' || ch > '9') return false;
            n = n * 10 + (ch - '0');
            if (n > 255) return false;
        }
        out.kind = Color::Kind::Idx;
        out.idx = static_cast<uint8_t>(n);
        return true;
    }
    std::string name = toLower(text);
    int base = 0;
    if (name.rfind("bright_", 0) == 0) {
        base = 8;
        name = name.substr(7);
    }
    if (name == "gray" || name == "grey") {
        out = Color::ansi(base == 8 ? 7 : 8);
        return true;
    }
    for (int i = 0; i < 8; ++i) {
        if (name == kAnsiNames[i]) {
            out = Color::ansi(base + i);
            return true;
        }
    }
    return false;
}

std::string sgrParams(const Style& s, ColorDepth depth) {
    std::string out;
    auto flag = [&](bool on, const char* code) {
        if (!on) return;
        if (!out.empty()) out += ';';
        out += code;
    };
    flag(s.bold, "1");
    flag(s.dim, "2");
    flag(s.italic, "3");
    flag(s.underline, "4");
    flag(s.strike, "9");
    appendColor(out, s.fg, false, depth);
    appendColor(out, s.bg, true, depth);
    return out;
}

// ---------------------------------------------------------------- themes

namespace {

struct Palette {
    uint32_t red, green, yellow, blue, purple, aqua, orange, gray, surface, bannerFg;
};

Theme makeTheme(const char* name, const Palette& p) {
    Theme t;
    t.name = name;
    const Color red = Color::rgb(p.red), green = Color::rgb(p.green), yellow = Color::rgb(p.yellow);
    const Color blue = Color::rgb(p.blue), purple = Color::rgb(p.purple), aqua = Color::rgb(p.aqua);
    const Color orange = Color::rgb(p.orange, 11), gray = Color::rgb(p.gray);

    t.heading[0] = blue;
    t.heading[1] = aqua;
    t.heading[2] = yellow;
    for (int i = 3; i < 6; ++i) t.heading[i] = gray;
    t.bullet[0] = orange;
    t.bullet[1] = aqua;
    t.bullet[2] = purple;
    t.quote = gray;
    t.codeBorder = gray;
    t.codeBadge = yellow;
    t.link = blue;
    t.wikilink = purple;
    t.inlineCode = orange;
    t.inlineCodeBg = Color::rgb(p.surface);
    t.dim = gray;
    t.tableHeader = yellow;
    t.tableBorder = gray;
    t.rowShade = Color::rgb(p.surface);
    t.callout[0] = blue;
    t.callout[1] = green;
    t.callout[2] = purple;
    t.callout[3] = orange;
    t.callout[4] = red;
    t.banner[0] = blue;
    t.banner[1] = yellow;
    t.banner[2] = orange;
    t.banner[3] = green;
    t.banner[4] = gray;
    t.banner[5] = purple;
    t.bannerFg = Color::rgb(p.bannerFg);
    auto set = [&](Role r, Color c) { t.syntax[static_cast<int>(r)] = c; };
    set(Role::Keyword, red);
    set(Role::Type, yellow);
    set(Role::String, green);
    set(Role::Number, purple);
    set(Role::Comment, gray);
    set(Role::Function, aqua);
    set(Role::Variable, blue);
    set(Role::Key, blue);
    set(Role::Add, green);
    set(Role::Del, red);
    set(Role::Meta, aqua);
    return t;
}

const std::vector<Theme>& allThemes() {
    static const std::vector<Theme> themes = [] {
        std::vector<Theme> v;
        const Palette gruvbox{0xfb4934, 0xb8bb26, 0xfabd2f, 0x83a598, 0xd3869b, 0x8ec07c, 0xfe8019, 0x928374, 0x3c3836, 0x282828};
        v.push_back(makeTheme("default", gruvbox));
        v.push_back(makeTheme("gruvbox", gruvbox));
        v.push_back(makeTheme("nord", {0xbf616a, 0xa3be8c, 0xebcb8b, 0x81a1c1, 0xb48ead, 0x8fbcbb, 0xd08770, 0x616e88, 0x3b4252, 0x2e3440}));
        v.push_back(makeTheme("dracula", {0xff5555, 0x50fa7b, 0xf1fa8c, 0xbd93f9, 0xff79c6, 0x8be9fd, 0xffb86c, 0x6272a4, 0x44475a, 0x282a36}));
        v.push_back(makeTheme("catppuccin", {0xf38ba8, 0xa6e3a1, 0xf9e2af, 0x89b4fa, 0xcba6f7, 0x94e2d5, 0xfab387, 0x6c7086, 0x313244, 0x1e1e2e}));
        v.push_back(makeTheme("solarized-dark", {0xdc322f, 0x859900, 0xb58900, 0x268bd2, 0x6c71c4, 0x2aa198, 0xcb4b16, 0x586e75, 0x073642, 0x002b36}));
        v.push_back(makeTheme("solarized-light", {0xdc322f, 0x859900, 0xb58900, 0x268bd2, 0x6c71c4, 0x2aa198, 0xcb4b16, 0x93a1a1, 0xeee8d5, 0xfdf6e3}));
        return v;
    }();
    return themes;
}

}  // namespace

const Theme* findTheme(std::string_view name) {
    const std::string n = toLower(name);
    for (const auto& t : allThemes()) {
        if (t.name == n) return &t;
    }
    return nullptr;
}

const std::vector<std::string>& themeNames() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> v;
        for (const auto& t : allThemes()) v.push_back(t.name);
        return v;
    }();
    return names;
}

// --------------------------------------------------------------- emitter

void Emitter::reset() {
    if (depth_ == ColorDepth::None) return;
    if (!curLink_.empty()) {
        out_ += "\x1b]8;;\x1b\\";
        curLink_.clear();
    }
    if (!cur_.isPlain()) {
        out_ += "\x1b[0m";
        cur_ = Style{};
    }
}

void Emitter::put(std::string_view text, const Style& style, const std::string& link) {
    if (text.empty()) return;
    if (depth_ == ColorDepth::None) {
        out_ += text;
        return;
    }
    const std::string& wantLink = osc8_ ? link : std::string();
    if (wantLink != curLink_) {
        out_ += "\x1b]8;;";
        out_ += wantLink;
        out_ += "\x1b\\";
        curLink_ = wantLink;
    }
    if (style != cur_) {
        out_ += "\x1b[0";
        const std::string p = sgrParams(style, depth_);
        if (!p.empty()) {
            out_ += ';';
            out_ += p;
        }
        out_ += 'm';
        cur_ = style;
    }
    out_ += text;
}

void Emitter::endLine() {
    reset();
    out_ += '\n';
}

}  // namespace catm
