#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace catm {

enum class ColorDepth { None, Ansi16, Ansi256, TrueColor };

struct Color {
    enum class Kind : uint8_t { None, Rgb, Idx, Ansi };
    Kind kind = Kind::None;
    uint8_t r = 0, g = 0, b = 0;
    uint8_t idx = 0;      // 0-255 palette index or 0-15 ANSI colour
    int8_t fallback16 = -1;  // explicit 16-colour substitute for Rgb

    bool operator==(const Color& o) const {
        return kind == o.kind && r == o.r && g == o.g && b == o.b && idx == o.idx;
    }
    bool operator!=(const Color& o) const { return !(*this == o); }
    bool isNone() const { return kind == Kind::None; }

    static Color rgb(uint32_t hex, int fb16 = -1);
    static Color ansi(int n);
};

struct Style {
    Color fg, bg;
    bool bold = false, italic = false, underline = false, dim = false, strike = false;

    bool operator==(const Style& o) const {
        return fg == o.fg && bg == o.bg && bold == o.bold && italic == o.italic && underline == o.underline &&
               dim == o.dim && strike == o.strike;
    }
    bool operator!=(const Style& o) const { return !(*this == o); }
    bool isPlain() const { return *this == Style{}; }
};

struct Span {
    std::string text;
    Style style;
    std::string link;  // URL for OSC8; empty when none
};

// Parses "#rrggbb", "0".."255" or an ANSI name ("red", "bright_blue"). Returns false when invalid.
bool parseColor(std::string_view text, Color& out);

// Returns the SGR parameter string (without ESC[ / m) for the style, or "" when plain.
std::string sgrParams(const Style& s, ColorDepth depth);

enum class Role { Keyword, Type, String, Number, Comment, Function, Variable, Key, Add, Del, Meta };

struct Theme {
    std::string name;
    Color heading[6];
    Color bullet[3];
    Color quote, codeBorder, codeBadge;
    Color link, wikilink, inlineCode, inlineCodeBg;
    Color dim;
    Color tableHeader, tableBorder, rowShade;
    Color callout[5];  // NOTE, TIP, IMPORTANT, WARNING, CAUTION
    Color banner[6];   // Findings, Questions, Risks, Decisions, OutOfScope, Plan
    Color bannerFg;
    Color syntax[11];  // indexed by Role

    const Color& syn(Role r) const { return syntax[static_cast<int>(r)]; }
};

// Returns nullptr for unknown names. Names are case-insensitive.
const Theme* findTheme(std::string_view name);
const std::vector<std::string>& themeNames();

// Accumulates styled text into a string, emitting the minimum SGR / OSC8 transitions.
class Emitter {
public:
    Emitter(std::string& out, ColorDepth depth, bool osc8) : out_(out), depth_(depth), osc8_(osc8) {}
    void put(std::string_view text, const Style& style, const std::string& link = {});
    void endLine();  // resets state and appends '\n'

private:
    void reset();
    std::string& out_;
    ColorDepth depth_;
    bool osc8_;
    Style cur_;
    std::string curLink_;
};

}  // namespace catm
