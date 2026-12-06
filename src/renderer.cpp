#include "renderer.hpp"

#include <algorithm>

#include "util.hpp"

namespace catm {

// ------------------------------------------------------------- semantics

Semantic matchSemantic(std::string_view headingText) {
    std::string t;
    for (char c : headingText) {
        if (c != '*' && c != '_' && c != '`' && c != '~') t += c;
    }
    std::string_view v = trim(t);
    // strip leading numbering: "3.", "3.1", "3.1.", "3)"
    if (!v.empty() && v[0] >= '0' && v[0] <= '9') {
        size_t i = 0;
        while (i < v.size() && ((v[i] >= '0' && v[i] <= '9') || v[i] == '.')) ++i;
        if (i < v.size() && v[i] == ')') ++i;
        if (i < v.size() && v[i] == ' ') v = trim(v.substr(i));
    }
    while (!v.empty() && (v.back() == ' ' || v.back() == ':' || v.back() == '.' || v.back() == ';' || v.back() == '!' ||
                          v.back() == '?' || v.back() == '-'))
        v.remove_suffix(1);
    const std::string s = toLower(v);

    struct Entry {
        const char* title;
        Semantic sem;
    };
    static const Entry kTable[] = {
        {"findings", Semantic::Findings},
        {"finding", Semantic::Findings},
        {"key findings", Semantic::Findings},
        {"key finding", Semantic::Findings},
        {"open questions", Semantic::Questions},
        {"open question", Semantic::Questions},
        {"questions", Semantic::Questions},
        {"question", Semantic::Questions},
        {"risks", Semantic::Risks},
        {"risk", Semantic::Risks},
        {"risks and mitigations", Semantic::Risks},
        {"risk and mitigations", Semantic::Risks},
        {"decision", Semantic::Decisions},
        {"decisions", Semantic::Decisions},
        {"decision log", Semantic::Decisions},
        {"out of scope", Semantic::OutOfScope},
        {"non-goals", Semantic::OutOfScope},
        {"non-goal", Semantic::OutOfScope},
        {"implementation plan", Semantic::Plan},
        {"implementation plans", Semantic::Plan},
        {"plan", Semantic::Plan},
        {"plans", Semantic::Plan},
        {"implementation phases", Semantic::Plan},
        {"implementation phase", Semantic::Plan},
    };
    for (const auto& e : kTable) {
        if (s == e.title) return e.sem;
    }
    return Semantic::None;
}

namespace {

enum class Align { None, Left, Center, Right };
enum class Kind { None, Para, Item, Heading, Code, Table, Rule, Meta, Callout };

struct ListLevel {
    int srcIndent = 0;
    int level = 0;
    int contentCols = 0;
};

struct Pending {
    Kind kind = Kind::None;  // None, Para or Item
    std::vector<std::string> lines;
    Span marker;
    int baseCols = 0;
    int contentCols = 0;
};

struct TableState {
    bool active = false;
    std::vector<std::string> header;
    std::vector<Align> align;
    std::vector<std::vector<std::string>> rows;
    int cols = 0;
};

struct QuoteSplit {
    int depth = 0;
    std::string_view rest;
};

QuoteSplit stripQuote(std::string_view s, int limit) {
    int d = 0;
    size_t i = 0;
    while (limit < 0 || d < limit) {
        size_t j = i;
        int indent = 0;
        while (j < s.size() && s[j] == ' ' && indent < 3) {
            ++j;
            ++indent;
        }
        if (j < s.size() && s[j] == '>') {
            ++d;
            i = j + 1;
            if (i < s.size() && s[i] == ' ') ++i;
        } else {
            break;
        }
    }
    return {d, s.substr(i)};
}

int leadingSpaces(std::string_view s) {
    int n = 0;
    while (static_cast<size_t>(n) < s.size() && s[static_cast<size_t>(n)] == ' ') ++n;
    return n;
}

std::vector<std::string> splitRow(std::string_view line) {
    line = trim(line);
    if (!line.empty() && line.front() == '|') line.remove_prefix(1);
    if (line.size() >= 1 && line.back() == '|' && (line.size() < 2 || line[line.size() - 2] != '\\')) line.remove_suffix(1);
    std::vector<std::string> cells;
    std::string cur;
    bool inCode = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (c == '\\' && i + 1 < line.size() && line[i + 1] == '|') {
            cur += '|';
            ++i;
        } else if (c == '`') {
            inCode = !inCode;
            cur += c;
        } else if (c == '|' && !inCode) {
            cells.emplace_back(trim(cur));
            cur.clear();
        } else {
            cur += c;
        }
    }
    cells.emplace_back(trim(cur));
    return cells;
}

bool parseDelimiterRow(std::string_view line, std::vector<Align>& align) {
    if (line.find('-') == std::string_view::npos) return false;
    for (char c : line) {
        if (c != '|' && c != '-' && c != ':' && c != ' ') return false;
    }
    auto cells = splitRow(line);
    align.clear();
    for (const auto& c : cells) {
        std::string_view v = c;
        const bool l = !v.empty() && v.front() == ':';
        const bool r = !v.empty() && v.back() == ':';
        if (l) v.remove_prefix(1);
        if (r && !v.empty()) v.remove_suffix(1);
        if (v.empty() || v.find_first_not_of('-') != std::string_view::npos) return false;
        align.push_back(l && r ? Align::Center : l ? Align::Left : r ? Align::Right : Align::None);
    }
    return !align.empty();
}

bool isAllChar(std::string_view s, char c) {
    return !s.empty() && s.find_first_not_of(c) == std::string_view::npos;
}

bool isHorizontalRule(std::string_view t) {
    if (t.empty() || (t[0] != '-' && t[0] != '*' && t[0] != '_')) return false;
    const char c = t[0];
    int count = 0;
    for (char x : t) {
        if (x == c) ++count;
        else if (x != ' ') return false;
    }
    return count >= 3;
}

struct ListMarker {
    bool ok = false;
    bool ordered = false;
    std::string number;  // "1." / "2)"
    size_t contentOffset = 0;
};

ListMarker parseListMarker(std::string_view t) {
    ListMarker m;
    if (t.empty()) return m;
    if (t[0] == '-' || t[0] == '*' || t[0] == '+') {
        if (t.size() == 1 || t[1] == ' ') {
            m.ok = true;
            m.contentOffset = t.size() == 1 ? 1 : 2;
        }
        return m;
    }
    size_t i = 0;
    while (i < t.size() && i < 9 && t[i] >= '0' && t[i] <= '9') ++i;
    if (i > 0 && i < t.size() && (t[i] == '.' || t[i] == ')') && (i + 1 == t.size() || t[i + 1] == ' ')) {
        m.ok = true;
        m.ordered = true;
        m.number = std::string(t.substr(0, i + 1));
        m.contentOffset = i + 1 == t.size() ? i + 1 : i + 2;
    }
    return m;
}

struct FenceInfo {
    bool ok = false;
    char ch = 0;
    size_t len = 0;
    std::string info;
};

FenceInfo parseFence(std::string_view t) {
    FenceInfo f;
    if (t.size() < 3 || (t[0] != '`' && t[0] != '~')) return f;
    size_t n = 0;
    while (n < t.size() && t[n] == t[0]) ++n;
    if (n < 3) return f;
    std::string_view info = trim(t.substr(n));
    if (t[0] == '`' && info.find('`') != std::string_view::npos) return f;
    f.ok = true;
    f.ch = t[0];
    f.len = n;
    f.info = std::string(info);
    return f;
}

struct CalloutInfo {
    bool ok = false;
    int type = 0;
    std::string label, title;
};

CalloutInfo parseCallout(std::string_view s) {
    CalloutInfo c;
    s = trim(s);
    if (s.size() < 4 || s[0] != '[' || s[1] != '!') return c;
    size_t e = s.find(']');
    if (e == std::string_view::npos) return c;
    const std::string type = toLower(s.substr(2, e - 2));
    static const char* kTypes[5] = {"note", "tip", "important", "warning", "caution"};
    for (int i = 0; i < 5; ++i) {
        if (type == kTypes[i]) {
            c.ok = true;
            c.type = i;
            c.label = type;
            for (auto& ch : c.label) ch = static_cast<char>(ch >= 'a' && ch <= 'z' ? ch - 'a' + 'A' : ch);
            std::string_view rest = s.substr(e + 1);
            if (!rest.empty() && (rest[0] == '+' || rest[0] == '-')) rest.remove_prefix(1);
            c.title = std::string(trim(rest));
            return c;
        }
    }
    return c;
}

}  // namespace

// -------------------------------------------------------------- renderer

struct Renderer::Impl {
    RenderOptions o;
    Sink sink;
    const Theme* theme;
    InlineContext ictx;
    std::string buf;

    size_t lineNo = 0;
    bool frontMatter = false;
    bool wrote = false;
    Kind last = Kind::None;
    int lastDepth = 0;
    int depth = 0;
    std::vector<Color> qcol;
    std::vector<ListLevel> list;
    Pending pend;
    TableState tbl;
    bool afterBlank = false;
    bool dimBody = false;
    int dimLevel = 0;

    bool inCode = false;
    FenceInfo fence;
    int fenceIndent = 0;
    int codeDepth = 0;
    int codeCols = 0;
    std::unique_ptr<Highlighter> hl;

    Impl(const RenderOptions& opt, Sink s) : o(opt), sink(std::move(s)) {
        theme = o.theme ? o.theme : findTheme("default");
        ictx.theme = theme;
        ictx.osc8 = o.osc8 && o.depth != ColorDepth::None;
    }

    bool ascii() const { return o.icons == IconSet::Ascii; }
    bool wrapProse() const { return o.wrap.value_or(true); }
    bool wrapCode() const { return o.wrap.value_or(false); }

    // ---- output helpers

    void out(const std::vector<Span>& prefix, const std::vector<Span>& content) {
        Emitter e(buf, o.depth, ictx.osc8);
        for (const auto& s : prefix) e.put(s.text, s.style, s.link);
        for (const auto& s : content) e.put(s.text, s.style, s.link);
        e.endLine();
        if (buf.size() > (1u << 16)) flushBuf();
    }

    void flushBuf() {
        if (!buf.empty()) {
            sink(buf);
            buf.clear();
        }
    }

    Style baseStyle() const {
        Style s;
        if (dimBody) {
            s.fg = theme->dim;
            s.dim = true;
        }
        return s;
    }

    int avail(int cols) const { return std::max(10, o.width - 2 * depth - cols); }

    std::vector<Span> quotePrefix(int d, bool trailingSpace) const {
        std::vector<Span> p;
        for (int k = 0; k < d; ++k) {
            Style s;
            s.fg = k < static_cast<int>(qcol.size()) ? qcol[static_cast<size_t>(k)] : theme->quote;
            std::string b = ascii() ? "|" : "\xE2\x96\x8C";
            if (trailingSpace || k + 1 < d) b += ' ';
            p.push_back(Span{b, s, {}});
        }
        return p;
    }

    std::vector<Span> prefix(int cols) const {
        auto p = quotePrefix(depth, true);
        if (cols > 0) p.push_back(Span{std::string(static_cast<size_t>(cols), ' '), Style{}, {}});
        return p;
    }

    void blank(int d) { out(quotePrefix(d, false), {}); }

    void startBlock(Kind k) {
        if (wrote && last != Kind::Callout && !(k == Kind::Item && last == Kind::Item)) blank(std::min(lastDepth, depth));
        last = k;
        lastDepth = depth;
        wrote = true;
    }

    std::string rule(int width) const {
        std::string r;
        for (int i = 0; i < width; ++i) r += ascii() ? "-" : "\xE2\x94\x80";
        return r;
    }

    // ---- block flushing

    void flushPending() {
        if (pend.kind == Kind::None) return;
        std::string text;
        for (size_t i = 0; i < pend.lines.size(); ++i) {
            std::string_view l = pend.lines[i];
            const bool last_ = i + 1 == pend.lines.size();
            const bool hard = !last_ && (l.size() >= 2 && l.substr(l.size() - 2) == "  ");
            const bool bs = !last_ && !l.empty() && l.back() == '\\';
            std::string_view t = trim(l);
            if (bs && !t.empty()) t.remove_suffix(1);
            text += t;
            if (!last_) text += (hard || bs) ? '\n' : ' ';
        }
        const Kind kind = pend.kind;
        const Pending p = std::move(pend);
        pend = Pending{};

        startBlock(kind == Kind::Item ? Kind::Item : Kind::Para);
        auto spans = parseInline(text, baseStyle(), ictx);
        const int w = avail(p.contentCols);
        auto lines = wrapProse() ? wrapSpans(spans, w) : wrapSpans(spans, 1 << 20);
        for (size_t i = 0; i < lines.size(); ++i) {
            if (i == 0 && kind == Kind::Item) {
                auto pre = quotePrefix(depth, true);
                if (p.baseCols > 0) pre.push_back(Span{std::string(static_cast<size_t>(p.baseCols), ' '), Style{}, {}});
                pre.push_back(p.marker);
                pre.push_back(Span{" ", Style{}, {}});
                out(pre, lines[i]);
            } else {
                out(prefix(p.contentCols), lines[i]);
            }
        }
    }

    void flushTable() {
        if (!tbl.active) return;
        tbl.active = false;
        renderTable();
        tbl = TableState{};
    }

    void closeCode() {
        if (!inCode) return;
        inCode = false;
        hl.reset();
        if (!o.plainCode) {
            auto pre = prefix(codeCols);
            Style bs;
            bs.fg = theme->codeBorder;
            std::string line = ascii() ? "+" : "\xE2\x95\xB0";
            line += rule(std::max(1, avail(codeCols) - 1));
            out(pre, {Span{line, bs, {}}});
        }
    }

    void flushAll() {
        flushPending();
        flushTable();
    }

    // ---- headings and banners

    std::string bannerIcon(Semantic s) const {
        if (o.icons == IconSet::None) return {};
        const bool a = ascii();
        switch (s) {
            case Semantic::Findings: return a ? "[F]" : "\xF0\x9F\x94\x8D";
            case Semantic::Questions: return a ? "[?]" : "\xE2\x9D\x93";
            case Semantic::Risks: return a ? "[!]" : "\xE2\x9A\xA0";
            case Semantic::Decisions: return a ? "[x]" : "\xE2\x9C\x94";
            case Semantic::Plan: return a ? "[P]" : "\xF0\x9F\x94\xA8";
            default: return {};
        }
    }

    void heading(int level, std::string_view text) {
        flushAll();
        list.clear();
        if (dimBody && level <= dimLevel) dimBody = false;
        const Semantic sem = level <= 3 ? matchSemantic(text) : Semantic::None;
        startBlock(Kind::Heading);
        if (sem != Semantic::None) {
            banner(sem, text);
            if (sem == Semantic::OutOfScope) {
                dimBody = true;
                dimLevel = level;
            }
            return;
        }
        Style hs;
        hs.fg = theme->heading[std::min(level, 6) - 1];
        hs.bold = level <= 3;
        const int indent = 2 * (level - 1);
        auto spans = parseInline(text, hs, ictx);
        auto lines = wrapSpans(spans, avail(indent));
        for (auto& l : lines) out(prefix(indent), l);
    }

    void banner(Semantic sem, std::string_view text) {
        const int idx = static_cast<int>(sem) - 1;
        Style bs;
        bs.bold = true;
        const bool colored = o.depth != ColorDepth::None;
        if (colored) {
            bs.fg = theme->bannerFg;
            bs.bg = theme->banner[idx];
        } else {
            bs.bold = false;
        }
        std::vector<Span> spans;
        const std::string icon = bannerIcon(sem);
        if (!icon.empty()) spans.push_back(Span{icon + " ", bs, {}});
        for (auto& s : parseInline(text, bs, ictx)) spans.push_back(std::move(s));
        const int w = avail(0);
        auto lines = wrapSpans(spans, w - 2);
        for (auto& l : lines) {
            std::vector<Span> row;
            const int used = spansWidth(l);
            if (colored) {
                row.push_back(Span{" ", bs, {}});
                for (auto& s : l) row.push_back(std::move(s));
                row.push_back(Span{std::string(static_cast<size_t>(std::max(0, w - used - 1)), ' '), bs, {}});
            } else {
                const std::string fill = ascii() ? "=" : "\xE2\x94\x81";
                row.push_back(Span{fill + fill + " ", Style{}, {}});
                for (auto& s : l) row.push_back(std::move(s));
                std::string tail = " ";
                for (int k = 0; k < w - used - 4; ++k) tail += fill;
                row.push_back(Span{tail, Style{}, {}});
            }
            out(prefix(0), row);
        }
    }

    // ---- callouts

    bool tryCallout(std::string_view rest) {
        CalloutInfo c = parseCallout(rest);
        if (!c.ok) return false;
        qcol.back() = theme->callout[c.type];
        startBlock(Kind::Callout);
        Style ls;
        ls.fg = theme->callout[c.type];
        ls.bold = true;
        std::string icon;
        if (o.icons != IconSet::None) {
            static const char* kUni[5] = {"\xE2\x84\xB9", "\xF0\x9F\x92\xA1", "\xE2\x9D\x97", "\xE2\x9A\xA0", "\xE2\x9B\x94"};
            static const char* kAsc[5] = {"[i]", "[+]", "[!]", "[!]", "[x]"};
            icon = (ascii() ? kAsc[c.type] : kUni[c.type]);
            icon += ' ';
        }
        std::vector<Span> spans{Span{icon + c.label, ls, {}}};
        if (!c.title.empty()) {
            Style ts = ls;
            ts.bold = false;
            spans.push_back(Span{" ", Style{}, {}});
            for (auto& s : parseInline(c.title, ts, ictx)) spans.push_back(std::move(s));
        }
        for (auto& l : wrapSpans(spans, avail(0))) out(prefix(0), l);
        return true;
    }

    // ---- code

    void openCode(const FenceInfo& f, int indent, int cols) {
        flushAll();
        inCode = true;
        fence = f;
        fenceIndent = indent;
        codeDepth = depth;
        codeCols = cols;
        startBlock(Kind::Code);
        std::string lang = f.info;
        size_t sp = lang.find(' ');
        if (sp != std::string::npos) lang.resize(sp);
        if (!lang.empty() && lang.front() == '{') {
            lang.erase(0, 1);
            while (!lang.empty() && lang.back() == '}') lang.pop_back();
            if (!lang.empty() && lang.front() == '.') lang.erase(0, 1);
        }
        hl = lang.empty() ? nullptr : Highlighter::create(lang, *theme);
        if (!o.plainCode) {
            Style bs;
            bs.fg = theme->codeBorder;
            std::vector<Span> row{Span{ascii() ? "+-" : "\xE2\x95\xAD\xE2\x94\x80", bs, {}}};
            int used = 2;
            if (!lang.empty()) {
                Style badge;
                badge.fg = theme->codeBadge;
                badge.bold = true;
                row.push_back(Span{" ", bs, {}});
                row.push_back(Span{lang, badge, {}});
                row.push_back(Span{" ", bs, {}});
                used += 2 + displayWidth(lang);
            }
            row.push_back(Span{rule(std::max(0, avail(cols) - used)), bs, {}});
            out(prefix(cols), row);
        }
    }

    void codeLine(std::string_view text) {
        std::string_view body = text;
        int strip = 0;
        while (strip < fenceIndent && !body.empty() && body.front() == ' ') {
            body.remove_prefix(1);
            ++strip;
        }
        std::vector<Span> spans;
        if (hl) spans = hl->highlight(body);
        else if (!body.empty()) spans.push_back(Span{std::string(body), Style{}, {}});

        auto pre = prefix(codeCols);
        int gutterW = 0;
        if (!o.plainCode) {
            Style gs;
            gs.fg = theme->codeBorder;
            pre.push_back(Span{ascii() ? "| " : "\xE2\x94\x82 ", gs, {}});
            gutterW = 2;
        }
        if (wrapCode()) {
            for (auto& l : hardWrapSpans(spans, avail(codeCols) - gutterW)) out(pre, l);
        } else {
            out(pre, spans);
        }
    }

    // ---- tables

    void renderTable() {
        const size_t nc = tbl.header.size();
        const Theme& t = *theme;
        Style hs = baseStyle();
        hs.bold = true;
        hs.fg = t.tableHeader;
        Style bs;
        bs.fg = t.tableBorder;
        const std::string vbar = ascii() ? "|" : "\xE2\x94\x82";

        using Cells = std::vector<std::vector<Span>>;
        std::vector<Cells> grid;
        {
            Cells h;
            for (const auto& c : tbl.header) h.push_back(parseInline(c, hs, ictx));
            grid.push_back(std::move(h));
            for (const auto& r : tbl.rows) {
                Cells row;
                for (size_t j = 0; j < nc; ++j) row.push_back(parseInline(j < r.size() ? r[j] : std::string(), baseStyle(), ictx));
                grid.push_back(std::move(row));
            }
        }
        std::vector<int> nat(nc, 1);
        for (const auto& row : grid) {
            for (size_t j = 0; j < nc; ++j) nat[j] = std::max(nat[j], spansWidth(row[j]));
        }
        const int cols = tbl.cols;
        const int total = avail(cols);
        const int room = total - (3 * static_cast<int>(nc) + 1);
        int sumNat = 0, sumFloor = 0;
        std::vector<int> floors(nc);
        for (size_t j = 0; j < nc; ++j) {
            sumNat += nat[j];
            floors[j] = std::min(8, nat[j]);
            sumFloor += floors[j];
        }
        startBlock(Kind::Table);
        const auto pre = prefix(cols);

        if (room < sumFloor || room < static_cast<int>(nc)) {
            // vertical layout
            if (grid.size() == 1) {
                std::string joined;
                for (size_t j = 0; j < nc; ++j) joined += (j ? " | " : "") + tbl.header[j];
                for (auto& l : wrapSpans(parseInline(joined, hs, ictx), total)) out(pre, l);
                return;
            }
            for (size_t r = 1; r < grid.size(); ++r) {
                if (r > 1) {
                    Style ds;
                    ds.fg = t.tableBorder;
                    out(pre, {Span{rule(total), ds, {}}});
                }
                for (size_t j = 0; j < nc; ++j) {
                    std::vector<Span> spans{Span{tbl.header[j] + ": ", hs, {}}};
                    for (auto& s : grid[r][j]) spans.push_back(s);
                    for (auto& l : wrapSpans(spans, total)) out(pre, l);
                }
            }
            return;
        }

        std::vector<int> w(nat);
        if (sumNat > room) {
            const int extra = room - sumFloor;
            int demand = 0;
            for (size_t j = 0; j < nc; ++j) demand += nat[j] - floors[j];
            int used = 0;
            for (size_t j = 0; j < nc; ++j) {
                w[j] = floors[j] + (demand > 0 ? extra * (nat[j] - floors[j]) / demand : 0);
                used += w[j];
            }
            for (size_t j = 0; j < nc && used < room; ++j) {
                if (w[j] < nat[j]) {
                    ++w[j];
                    ++used;
                    if (j + 1 == nc) j = static_cast<size_t>(-1);
                }
            }
        }

        auto border = [&](const char* l, const char* m, const char* r, const char* fill) {
            std::string s = ascii() ? "+" : l;
            for (size_t j = 0; j < nc; ++j) {
                for (int k = 0; k < w[j] + 2; ++k) s += ascii() ? "-" : fill;
                s += ascii() ? "+" : (j + 1 == nc ? r : m);
            }
            out(pre, {Span{s, bs, {}}});
        };

        auto emitRow = [&](const Cells& cells, bool shaded) {
            std::vector<std::vector<std::vector<Span>>> wrapped(nc);
            size_t height = 1;
            for (size_t j = 0; j < nc; ++j) {
                wrapped[j] = wrapSpans(cells[j], w[j]);
                height = std::max(height, wrapped[j].size());
            }
            for (size_t k = 0; k < height; ++k) {
                std::vector<Span> line{Span{vbar, bs, {}}};
                for (size_t j = 0; j < nc; ++j) {
                    std::vector<Span> cell = k < wrapped[j].size() ? wrapped[j][k] : std::vector<Span>{};
                    const int pad = std::max(0, w[j] - spansWidth(cell));
                    int left = 0;
                    if (tbl.align[j] == Align::Right) left = pad;
                    else if (tbl.align[j] == Align::Center) left = pad / 2;
                    line.push_back(Span{std::string(static_cast<size_t>(1 + left), ' '), Style{}, {}});
                    for (auto& s : cell) line.push_back(std::move(s));
                    line.push_back(Span{std::string(static_cast<size_t>(1 + pad - left), ' '), Style{}, {}});
                    line.push_back(Span{vbar, bs, {}});
                }
                if (shaded) {
                    for (auto& s : line) s.style.bg = t.rowShade;
                }
                out(pre, line);
            }
        };

        border("\xE2\x94\x8C", "\xE2\x94\xAC", "\xE2\x94\x90", "\xE2\x94\x80");
        emitRow(grid[0], false);
        border("\xE2\x94\x9C", "\xE2\x94\xBC", "\xE2\x94\xA4", "\xE2\x94\x80");
        for (size_t r = 1; r < grid.size(); ++r) emitRow(grid[r], r % 2 == 0);
        border("\xE2\x94\x94", "\xE2\x94\xB4", "\xE2\x94\x98", "\xE2\x94\x80");
    }

    // ---- line processing

    void rule_(int cols) {
        startBlock(Kind::Rule);
        Style ds;
        ds.fg = theme->dim;
        out(prefix(0), {Span{rule(avail(cols)), ds, {}}});
    }

    void setDepth(int d, std::string_view rest, bool& consumed) {
        consumed = false;
        const int old = depth;
        if (d > old) {
            for (int k = old; k < d; ++k) qcol.push_back(theme->quote);
            depth = d;
            list.clear();
            if (tryCallout(rest)) consumed = true;
        } else {
            depth = d;
            qcol.resize(static_cast<size_t>(d));
            list.clear();
            if (d == 0) lastDepth = 0;
        }
    }

    bool startsBlock(std::string_view rest) const {
        const std::string_view t = ltrim(rest);
        const int indent = leadingSpaces(rest);
        if (indent > 3 && list.empty()) return false;
        if (parseFence(t).ok) return true;
        if (!t.empty() && t[0] == '#') {
            size_t n = 0;
            while (n < t.size() && t[n] == '#') ++n;
            if (n <= 6 && (n == t.size() || t[n] == ' ')) return true;
        }
        if (isHorizontalRule(t)) return true;
        return parseListMarker(t).ok;
    }

    void process(std::string_view line) {
        if (lineNo == 0 && line == "---") {
            frontMatter = true;
            startBlock(Kind::Meta);
            metaLine(line);
            return;
        }
        if (frontMatter) {
            metaLine(line);
            if (line == "---" || line == "...") {
                frontMatter = false;
                last = Kind::Meta;
            }
            return;
        }

        if (inCode) {
            QuoteSplit q = stripQuote(line, codeDepth);
            if (q.depth >= codeDepth) {
                std::string_view t = ltrim(q.rest);
                FenceInfo f = parseFence(t);
                if (f.ok && f.ch == fence.ch && f.len >= fence.len && trim(t.substr(f.len)).empty() &&
                    leadingSpaces(q.rest) <= std::max(3, fenceIndent + 3)) {
                    closeCode();
                    return;
                }
                codeLine(q.rest);
                return;
            }
            closeCode();
        }

        QuoteSplit q = stripQuote(line, -1);
        std::string_view rest = q.rest;
        bool blankLine = trim(rest).empty();

        if (q.depth != depth) {
            const bool lazy = q.depth < depth && pend.kind != Kind::None && !blankLine && !startsBlock(rest);
            if (!lazy) {
                flushAll();
                bool consumed = false;
                setDepth(q.depth, rest, consumed);
                if (consumed) {
                    afterBlank = false;
                    return;
                }
            }
        }

        if (tbl.active) {
            if (!blankLine && rest.find('|') != std::string_view::npos) {
                auto cells = splitRow(rest);
                tbl.rows.push_back(std::move(cells));
                return;
            }
            flushTable();
        }

        if (blankLine) {
            flushPending();
            afterBlank = true;
            return;
        }

        const int indent = leadingSpaces(rest);
        const std::string_view t = ltrim(rest);
        const bool wasAfterBlank = afterBlank;
        afterBlank = false;

        // fenced code
        if (const FenceInfo f = parseFence(t); f.ok && (indent < 4 || !list.empty())) {
            int cols = 0;
            if (!list.empty() && indent > 0) cols = list.back().contentCols;
            else list.clear();
            openCode(f, indent - cols > 0 ? indent - cols : 0, cols);
            return;
        }

        // table delimiter row
        if (pend.kind == Kind::Para && !pend.lines.empty() && t.find('-') != std::string_view::npos) {
            std::vector<Align> align;
            if (parseDelimiterRow(t, align) && pend.lines.back().find('|') != std::string::npos) {
                auto header = splitRow(pend.lines.back());
                if (header.size() == align.size()) {
                    const int cols = pend.contentCols;
                    pend.lines.pop_back();
                    if (pend.lines.empty()) pend = Pending{};
                    else flushPending();
                    tbl.active = true;
                    tbl.header = std::move(header);
                    tbl.align = std::move(align);
                    tbl.cols = cols;
                    return;
                }
            }
        }

        // ATX heading
        if (indent < 4 && !t.empty() && t[0] == '#') {
            size_t n = 0;
            while (n < t.size() && t[n] == '#') ++n;
            if (n <= 6 && (n == t.size() || t[n] == ' ')) {
                std::string_view text = trim(t.substr(n));
                size_t e = text.size();
                while (e > 0 && text[e - 1] == '#') --e;
                if (e == 0 || text[e - 1] == ' ') text = trim(text.substr(0, e));
                heading(static_cast<int>(n), text);
                return;
            }
        }

        // setext heading
        if (indent < 4 && pend.kind == Kind::Para && !pend.lines.empty()) {
            const std::string_view u = trim(t);
            if (isAllChar(u, '=') || isAllChar(u, '-')) {
                std::string text;
                for (size_t i = 0; i < pend.lines.size(); ++i) {
                    if (i) text += ' ';
                    text += trim(pend.lines[i]);
                }
                pend = Pending{};
                heading(u[0] == '=' ? 1 : 2, text);
                return;
            }
        }

        if (indent < 4 && isHorizontalRule(t)) {
            flushAll();
            list.clear();
            rule_(0);
            return;
        }

        const ListMarker m = parseListMarker(t);
        if (m.ok) {
            flushPending();
            beginItem(indent, m, t);
            return;
        }

        // paragraph or continuation
        if (pend.kind != Kind::None) {
            pend.lines.emplace_back(t);
            return;
        }
        int cols = 0;
        if (!list.empty()) {
            if (indent > 0 || !wasAfterBlank) cols = list.back().contentCols;
            if (indent == 0 && wasAfterBlank) list.clear();
        }
        if (indent == 0 && list.empty()) cols = 0;
        pend = Pending{};
        pend.kind = Kind::Para;
        pend.baseCols = pend.contentCols = cols;
        pend.lines.emplace_back(t);
    }

    void beginItem(int indent, const ListMarker& m, std::string_view t) {
        while (!list.empty() && list.back().srcIndent > indent) list.pop_back();
        if (list.empty() || list.back().srcIndent < indent) {
            ListLevel lv;
            lv.srcIndent = indent;
            lv.level = static_cast<int>(list.size());
            list.push_back(lv);
        }
        ListLevel& lv = list.back();
        std::string_view content = t.substr(std::min(m.contentOffset, t.size()));
        std::string markerText;
        Style ms;
        ms.fg = theme->bullet[static_cast<size_t>(lv.level) % 3];
        bool task = false;
        if (content.size() >= 3 && content[0] == '[' && (content[1] == ' ' || content[1] == 'x' || content[1] == 'X') &&
            content[2] == ']' && (content.size() == 3 || content[3] == ' ')) {
            task = true;
            const bool done = content[1] != ' ';
            if (ascii()) markerText = done ? "[x]" : "[ ]";
            else markerText = done ? "\xE2\x98\x91" : "\xE2\x98\x90";
            ms.fg = done ? theme->callout[1] : theme->bullet[0];
            content = content.size() == 3 ? std::string_view() : content.substr(4);
        }
        if (!task) {
            if (m.ordered) markerText = m.number;
            else if (ascii()) markerText = lv.level % 3 == 0 ? "*" : lv.level % 3 == 1 ? "-" : "+";
            else markerText = lv.level % 3 == 0 ? "\xE2\x80\xA2" : lv.level % 3 == 1 ? "\xE2\x97\xA6" : "\xE2\x96\xAA";
        }
        pend = Pending{};
        pend.kind = Kind::Item;
        pend.baseCols = 2 * lv.level;
        pend.contentCols = pend.baseCols + displayWidth(markerText) + 1;
        pend.marker = Span{markerText, ms, {}};
        lv.contentCols = pend.contentCols;
        pend.lines.emplace_back(content);
    }

    void metaLine(std::string_view l) {
        Style ds;
        ds.fg = theme->dim;
        ds.dim = true;
        out(prefix(0), {Span{std::string(l), ds, {}}});
    }

    void finish() {
        flushAll();
        closeCode();
        flushBuf();
    }
};

Renderer::Renderer(const RenderOptions& options, Sink sink) : impl_(std::make_unique<Impl>(options, std::move(sink))) {}
Renderer::~Renderer() = default;

void Renderer::fileHeader(std::string_view name, bool first) {
    Impl& s = *impl_;
    if (!first) s.out({}, {});
    Style ds;
    ds.fg = s.theme->dim;
    ds.dim = true;
    s.out({}, {Span{"\xE2\x94\x80\xE2\x94\x80 " + std::string(name) + " \xE2\x94\x80\xE2\x94\x80", ds, {}}});
    s.wrote = false;
}

void Renderer::feedLine(std::string_view rawLine) {
    Impl& s = *impl_;
    if (!rawLine.empty() && rawLine.back() == '\r') rawLine.remove_suffix(1);
    if (s.lineNo == 0 && rawLine.substr(0, 3) == "\xEF\xBB\xBF") rawLine.remove_prefix(3);
    const std::string line = sanitizeLine(rawLine);
    s.process(line);
    ++s.lineNo;
}

void Renderer::finish() { impl_->finish(); }
void Renderer::flush() { impl_->flushBuf(); }

std::string renderToString(std::string_view markdown, const RenderOptions& options) {
    std::string result;
    Renderer r(options, [&](std::string_view chunk) { result.append(chunk); });
    size_t i = 0;
    while (i < markdown.size()) {
        size_t e = markdown.find('\n', i);
        if (e == std::string_view::npos) e = markdown.size();
        r.feedLine(markdown.substr(i, e - i));
        i = e + 1;
    }
    r.finish();
    return result;
}

}  // namespace catm
