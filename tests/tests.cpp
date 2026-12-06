#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "renderer.hpp"
#include "util.hpp"

namespace {

int g_failures = 0;
int g_checks = 0;

#define CHECK(cond)                                                                \
    do {                                                                           \
        ++g_checks;                                                                \
        if (!(cond)) {                                                             \
            ++g_failures;                                                          \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                          \
    } while (0)

std::string readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

catm::RenderOptions plainOptions(int width = 80) {
    catm::RenderOptions o;
    o.width = width;
    o.depth = catm::ColorDepth::None;
    o.icons = catm::IconSet::Ascii;
    return o;
}

std::vector<std::string> splitLines(const std::string& s) {
    std::vector<std::string> lines;
    std::string cur;
    for (char c : s) {
        if (c == '\n') {
            lines.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

void testWidth() {
    CHECK(catm::displayWidth("abc") == 3);
    CHECK(catm::displayWidth("\xE6\x97\xA5\xE6\x9C\xAC") == 4);      // CJK
    CHECK(catm::displayWidth("\xF0\x9F\x9A\x80") == 2);              // emoji
    CHECK(catm::displayWidth("e\xCC\x81") == 1);                     // combining accent
    CHECK(catm::sanitizeLine("a\x1b[31mb") == "a\xEF\xBF\xBD[31mb");  // escape neutralised
    CHECK(catm::sanitizeLine("\xFF\xFE") == "\xEF\xBF\xBD\xEF\xBF\xBD");
    CHECK(catm::sanitizeLine("a\tb") == "a   b");
}

void testSemantic() {
    using catm::Semantic;
    struct Case {
        const char* text;
        Semantic expected;
    };
    const Case cases[] = {
        {"Findings", Semantic::Findings},
        {"Finding", Semantic::Findings},
        {"Key Findings", Semantic::Findings},
        {"Open Questions", Semantic::Questions},
        {"open question", Semantic::Questions},
        {"Questions", Semantic::Questions},
        {"Risks", Semantic::Risks},
        {"RISK", Semantic::Risks},
        {"Risks and Mitigations", Semantic::Risks},
        {"Decision", Semantic::Decisions},
        {"Decisions", Semantic::Decisions},
        {"Decision Log", Semantic::Decisions},
        {"Out of Scope", Semantic::OutOfScope},
        {"Non-Goals", Semantic::OutOfScope},
        {"Implementation Plan", Semantic::Plan},
        {"Plan", Semantic::Plan},
        {"Implementation Phases", Semantic::Plan},
        {"3. Risks", Semantic::Risks},
        {"3.1 Findings", Semantic::Findings},
        {"10. Open Questions:", Semantic::Questions},
        {"  **Decision**  ", Semantic::Decisions},
        {"Findings Outside Scope", Semantic::None},
        {"Risk Register", Semantic::None},
        {"Planning", Semantic::None},
        {"Plan details", Semantic::None},
        {"Overview", Semantic::None},
    };
    for (const auto& c : cases) {
        const bool ok = catm::matchSemantic(c.text) == c.expected;
        if (!ok) std::fprintf(stderr, "semantic mismatch: '%s'\n", c.text);
        CHECK(ok);
    }

    const auto o = plainOptions();
    CHECK(catm::renderToString("## Risks\n", o).find("[!] Risks") != std::string::npos);
    CHECK(catm::renderToString("#### Risks\n", o).find("[!]") == std::string::npos);  // level 4 is not semantic
    CHECK(catm::renderToString("## Findings Outside Scope\n", o).find("[F]") == std::string::npos);
    auto none = o;
    none.icons = catm::IconSet::None;
    CHECK(catm::renderToString("## Plan\n", none).find("[P]") == std::string::npos);
    auto uni = o;
    uni.icons = catm::IconSet::Unicode;
    CHECK(catm::renderToString("## Findings\n", uni).find("\xF0\x9F\x94\x8D") != std::string::npos);
}

void testNoEscapesWhenPlain() {
    const std::string md = readFile(std::string(CATM_TEST_DIR) + "/golden/elements.md");
    CHECK(!md.empty());
    const std::string plain = catm::renderToString(md, plainOptions());
    CHECK(plain.find('\x1b') == std::string::npos);
    auto color = plainOptions();
    color.depth = catm::ColorDepth::TrueColor;
    CHECK(catm::renderToString(md, color).find('\x1b') != std::string::npos);
}

void testTableWidths() {
    const std::string md =
        "| Name | Description | Owner | Status |\n"
        "|------|-------------|-------|--------|\n"
        "| Alpha | A fairly long description that has to wrap inside its column | Team A | Open |\n"
        "| \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E | \xF0\x9F\x9A\x80 rocket launch description text | Team B | Closed |\n"
        "| averyveryverylongunbreakablewordinacell | x | y | z |\n";
    for (int w : {40, 60, 80}) {
        const std::string out = catm::renderToString(md, plainOptions(w));
        for (const auto& line : splitLines(out)) {
            if (catm::displayWidth(line) > w) std::fprintf(stderr, "width %d overflow: %s\n", w, line.c_str());
            CHECK(catm::displayWidth(line) <= w);
        }
        CHECK(!out.empty());
    }
    // 4 columns at width 40 cannot satisfy the 8-cell minimum: vertical layout
    const std::string narrow = catm::renderToString(md, plainOptions(40));
    CHECK(narrow.find("Owner: Team A") != std::string::npos);
    CHECK(catm::renderToString(md, plainOptions(80)).find("Owner: ") == std::string::npos);

    // alignment markers
    const std::string al = catm::renderToString("| a | b |\n|:-:|--:|\n| x | y |\n", plainOptions());
    CHECK(al.find("| x |") != std::string::npos);
}

void testBlocks() {
    const auto o = plainOptions(60);
    const std::string list = catm::renderToString("- a\n  - b\n1. one\n", o);
    CHECK(list.find("* a") != std::string::npos);
    CHECK(list.find("  - b") != std::string::npos);
    CHECK(list.find("1. one") != std::string::npos);

    const std::string quote = catm::renderToString("> [!NOTE] Title\n> body\n", o);
    CHECK(quote.find("NOTE Title") != std::string::npos);
    CHECK(quote.find("| body") != std::string::npos);
    CHECK(catm::renderToString("> [!BOGUS]\n> x\n", o).find("[!BOGUS]") != std::string::npos);

    // links: URL in parentheses when OSC8 is off, escape only when on
    CHECK(catm::renderToString("[t](https://x.y)\n", o).find("t (https://x.y)") != std::string::npos);
    auto osc = plainOptions();
    osc.depth = catm::ColorDepth::TrueColor;
    osc.osc8 = true;
    const std::string linked = catm::renderToString("[t](https://x.y)\n", osc);
    CHECK(linked.find("\x1b]8;;https://x.y\x1b\\") != std::string::npos);
    CHECK(linked.find("(https://x.y)") == std::string::npos);

    // code: plain mode has no frame, default mode has badge and gutter
    auto plainCode = o;
    plainCode.plainCode = true;
    const std::string fenced = "```csharp\nvar x = 1;\n```\n";
    CHECK(catm::renderToString(fenced, plainCode) == "var x = 1;\n");
    const std::string framed = catm::renderToString(fenced, o);
    CHECK(framed.find("csharp") != std::string::npos);
    CHECK(framed.find("| var x = 1;") != std::string::npos);

    // code wrap
    auto wrapOn = plainCode;
    wrapOn.width = 20;
    wrapOn.wrap = true;
    CHECK(splitLines(catm::renderToString("```\n0123456789012345678901234567890\n```\n", wrapOn)).size() == 2);

    // out of scope dims the body only until the next heading
    auto dim = plainOptions();
    dim.depth = catm::ColorDepth::TrueColor;
    const std::string oos = catm::renderToString("## Out of Scope\n\nbody\n\n## Next\n\nafter\n", dim);
    CHECK(oos.find("\x1b[0;2;38;2;146;131;116mbody") != std::string::npos);
    CHECK(oos.find("\x1b[0;2;38;2;146;131;116mafter") == std::string::npos);

    // front matter, hr and setext
    const std::string fm = catm::renderToString("---\ntitle: x\n---\n\nText\n\nHeading\n=======\n", o);
    CHECK(fm.find("title: x") != std::string::npos);
    CHECK(fm.find("Heading") != std::string::npos && fm.find("=====") == std::string::npos);
}

void testColorDepth() {
    auto o = plainOptions();
    o.depth = catm::ColorDepth::TrueColor;
    CHECK(catm::renderToString("# H\n", o).find("38;2;131;165;152") != std::string::npos);
    o.depth = catm::ColorDepth::Ansi256;
    CHECK(catm::renderToString("# H\n", o).find("38;5;") != std::string::npos);
    o.depth = catm::ColorDepth::Ansi16;
    const std::string s = catm::renderToString("# H\n## Risks\n", o);
    CHECK(s.find("38;2") == std::string::npos && s.find("38;5") == std::string::npos);
    CHECK(s.find("103") != std::string::npos);  // orange banner falls back to bright yellow background
}

void testGoldens() {
    const std::string dir = std::string(CATM_TEST_DIR) + "/golden/";
    const std::string md = readFile(dir + "elements.md");
    const bool update = std::getenv("CATM_UPDATE_GOLDEN") != nullptr;

    auto check = [&](const std::string& name, const catm::RenderOptions& o) {
        const std::string actual = catm::renderToString(md, o);
        const std::string path = dir + name;
        if (update) {
            std::ofstream(path, std::ios::binary) << actual;
            return;
        }
        const std::string expected = readFile(path);
        if (expected != actual) std::fprintf(stderr, "golden mismatch: %s\n", name.c_str());
        CHECK(expected == actual);
    };

    for (const auto& name : catm::themeNames()) {
        catm::RenderOptions o;
        o.width = 80;
        o.depth = catm::ColorDepth::TrueColor;
        o.theme = catm::findTheme(name);
        check("elements." + name + ".ansi", o);
    }
    catm::RenderOptions o;
    o.width = 80;
    o.depth = catm::ColorDepth::Ansi16;
    check("elements.ansi16.ansi", o);
    o.depth = catm::ColorDepth::None;
    check("elements.plain.txt", o);
    o.icons = catm::IconSet::Ascii;
    o.plainCode = true;
    o.width = 50;
    check("elements.ascii-plaincode-w50.txt", o);
}

}  // namespace

int main() {
    testWidth();
    testSemantic();
    testNoEscapesWhenPlain();
    testTableWidths();
    testBlocks();
    testColorDepth();
    testGoldens();
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
