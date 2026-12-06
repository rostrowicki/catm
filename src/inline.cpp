#include "inline.hpp"

#include <algorithm>

#include "util.hpp"

namespace catm {
namespace {

bool isAscPunct(char c) {
    return (c >= '!' && c <= '/') || (c >= ':' && c <= '@') || (c >= '[' && c <= '`') || (c >= '{' && c <= '~');
}
bool isAlnumByte(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           static_cast<unsigned char>(c) >= 0x80;
}

void appendSpan(std::vector<Span>& out, std::string_view text, const Style& st, const std::string& link) {
    if (text.empty()) return;
    if (!out.empty() && out.back().style == st && out.back().link == link) {
        out.back().text.append(text);
    } else {
        out.push_back(Span{std::string(text), st, link});
    }
}

class Parser {
public:
    Parser(const InlineContext& ctx, std::vector<Span>& out) : ctx_(ctx), out_(out) {}

    void parse(std::string_view s, const Style& st, const std::string& link, int depth = 0) {
        std::string lit;
        auto flush = [&] {
            if (!lit.empty()) {
                emitText(lit, st, link);
                lit.clear();
            }
        };
        size_t i = 0;
        const size_t n = s.size();
        while (i < n) {
            const char c = s[i];
            if (c == '\\' && i + 1 < n && isAscPunct(s[i + 1])) {
                lit += s[i + 1];
                i += 2;
                continue;
            }
            if (c == '`') {
                size_t run = 1;
                while (i + run < n && s[i + run] == '`') ++run;
                size_t j = i + run;
                size_t close = std::string_view::npos;
                while (j < n) {
                    if (s[j] == '`') {
                        size_t r = 1;
                        while (j + r < n && s[j + r] == '`') ++r;
                        if (r == run) {
                            close = j;
                            break;
                        }
                        j += r;
                    } else {
                        ++j;
                    }
                }
                if (close != std::string_view::npos) {
                    flush();
                    std::string_view code = s.substr(i + run, close - (i + run));
                    if (code.size() >= 2 && code.front() == ' ' && code.back() == ' ' && trim(code).size() > 0)
                        code = code.substr(1, code.size() - 2);
                    Style cs = st;
                    cs.fg = ctx_.theme->inlineCode;
                    cs.bg = ctx_.theme->inlineCodeBg;
                    emitText(code, cs, link);
                    i = close + run;
                } else {
                    lit.append(run, '`');
                    i += run;
                }
                continue;
            }
            if (c == '!' && i + 1 < n && s[i + 1] == '[' && depth < 8) {
                size_t cb = matchBracket(s, i + 1);
                if (cb != npos && cb + 1 < n && s[cb + 1] == '(' && matchParen(s, cb + 1) != npos) {
                    flush();
                    const size_t cp = matchParen(s, cb + 1);
                    Style is = st;
                    is.dim = true;
                    is.italic = true;
                    std::string label = "[image: " + std::string(s.substr(i + 2, cb - (i + 2))) + "]";
                    emitText(label, is, link);
                    i = cp + 1;
                    continue;
                }
            }
            if (c == '[' && depth < 8) {
                if (i + 1 < n && s[i + 1] == '[') {
                    size_t e = s.find("]]", i + 2);
                    if (e != npos && e > i + 2) {
                        flush();
                        std::string_view body = s.substr(i + 2, e - (i + 2));
                        size_t bar = body.find('|');
                        std::string_view label = bar == npos ? body : body.substr(bar + 1);
                        Style ws = st;
                        ws.fg = ctx_.theme->wikilink;
                        emitText(label, ws, link);
                        i = e + 2;
                        continue;
                    }
                }
                size_t cb = matchBracket(s, i);
                if (cb != npos && cb + 1 < n && s[cb + 1] == '(') {
                    size_t cp = matchParen(s, cb + 1);
                    if (cp != npos) {
                        flush();
                        std::string_view inner = s.substr(i + 1, cb - (i + 1));
                        std::string url = destination(s.substr(cb + 2, cp - (cb + 2)));
                        Style ls = st;
                        ls.underline = true;
                        ls.fg = ctx_.theme->link;
                        parse(inner, ls, url, depth + 1);
                        if (!ctx_.osc8 && !url.empty() && trim(inner) != url) {
                            Style ds = st;
                            ds.dim = true;
                            emitText(" (" + url + ")", ds, link);
                        }
                        i = cp + 1;
                        continue;
                    }
                }
            }
            if (c == '<') {
                size_t e = s.find('>', i + 1);
                if (e != npos) {
                    std::string_view body = s.substr(i + 1, e - (i + 1));
                    if ((body.rfind("http://", 0) == 0 || body.rfind("https://", 0) == 0) &&
                        body.find(' ') == npos) {
                        flush();
                        Style ls = st;
                        ls.underline = true;
                        ls.fg = ctx_.theme->link;
                        emitText(body, ls, std::string(body));
                        i = e + 1;
                        continue;
                    }
                }
            }
            if (c == 'h' && (i == 0 || !isAlnumByte(s[i - 1])) &&
                (s.substr(i, 7) == "http://" || s.substr(i, 8) == "https://")) {
                size_t e = i;
                while (e < n && s[e] != ' ' && s[e] != '<' && s[e] != '>') ++e;
                while (e > i && std::string_view(".,;:!?'\"*_~").find(s[e - 1]) != npos) --e;
                while (e > i && s[e - 1] == ')' && std::count(s.begin() + static_cast<std::ptrdiff_t>(i), s.begin() + static_cast<std::ptrdiff_t>(e), '(') <
                                                       std::count(s.begin() + static_cast<std::ptrdiff_t>(i), s.begin() + static_cast<std::ptrdiff_t>(e), ')'))
                    --e;
                if (e > i + 8) {
                    flush();
                    Style ls = st;
                    ls.underline = true;
                    ls.fg = ctx_.theme->link;
                    std::string_view url = s.substr(i, e - i);
                    emitText(url, ls, std::string(url));
                    i = e;
                    continue;
                }
            }
            if ((c == '*' || c == '_' || c == '~') && depth < 16) {
                if (tryEmphasis(s, i, st, link, lit, flush, depth)) continue;
            }
            lit += c;
            ++i;
        }
        flush();
    }

private:
    static constexpr size_t npos = std::string_view::npos;

    void emitText(std::string_view t, const Style& st, const std::string& link) {
        size_t start = 0;
        while (true) {
            size_t nl = t.find('\n', start);
            if (nl == npos) {
                appendSpan(out_, t.substr(start), st, link);
                return;
            }
            appendSpan(out_, t.substr(start, nl - start), st, link);
            out_.push_back(Span{"\n", Style{}, {}});
            start = nl + 1;
        }
    }

    static size_t matchBracket(std::string_view s, size_t open) {
        int depth = 0;
        for (size_t j = open; j < s.size(); ++j) {
            if (s[j] == '\\') {
                ++j;
            } else if (s[j] == '[') {
                ++depth;
            } else if (s[j] == ']' && --depth == 0) {
                return j;
            }
        }
        return npos;
    }

    static size_t matchParen(std::string_view s, size_t open) {
        int depth = 0;
        for (size_t j = open; j < s.size(); ++j) {
            if (s[j] == '\\') {
                ++j;
            } else if (s[j] == '(') {
                ++depth;
            } else if (s[j] == ')' && --depth == 0) {
                return j;
            }
        }
        return npos;
    }

    static std::string destination(std::string_view d) {
        d = trim(d);
        if (!d.empty() && d.front() == '<') {
            size_t e = d.find('>');
            if (e != npos) return std::string(d.substr(1, e - 1));
        }
        size_t sp = d.find(' ');
        return std::string(sp == npos ? d : d.substr(0, sp));
    }

    static size_t findCloser(std::string_view s, size_t from, char c, size_t k) {
        const size_t n = s.size();
        size_t j = from;
        while (j < n) {
            if (s[j] == '\\') {
                j += 2;
                continue;
            }
            if (s[j] == '`') {
                size_t r = 1;
                while (j + r < n && s[j + r] == '`') ++r;
                size_t e = j + r;
                bool found = false;
                while (e < n) {
                    if (s[e] == '`') {
                        size_t r2 = 1;
                        while (e + r2 < n && s[e + r2] == '`') ++r2;
                        if (r2 == r) {
                            found = true;
                            e += r2;
                            break;
                        }
                        e += r2;
                    } else {
                        ++e;
                    }
                }
                j = found ? e : j + r;
                continue;
            }
            if (s[j] == c) {
                size_t r = 1;
                while (j + r < n && s[j + r] == c) ++r;
                const bool spaceBefore = j == 0 || s[j - 1] == ' ';
                const bool wordAfter = c == '_' && j + r < n && isAlnumByte(s[j + r]);
                const bool sizeOk = k == 1 ? r == 1 : r >= k;
                if (j > from && !spaceBefore && !wordAfter && sizeOk) return j;
                j += r;
                continue;
            }
            ++j;
        }
        return npos;
    }

    template <typename Flush>
    bool tryEmphasis(std::string_view s, size_t& i, const Style& st, const std::string& link, std::string& lit,
                     Flush& flush, int depth) {
        const size_t n = s.size();
        const char c = s[i];
        size_t run = 1;
        while (i + run < n && s[i + run] == c) ++run;
        auto literal = [&] {
            lit.append(run, c);
            i += run;
            return true;
        };
        if (run > 3 || (c == '~' && run != 2)) return literal();
        if (c == '_' && i > 0 && isAlnumByte(s[i - 1])) return literal();
        if (i + run >= n || s[i + run] == ' ') return literal();
        for (size_t k = std::min<size_t>(run, 3); k >= 1; --k) {
            if (c == '~' && k != 2) break;
            const size_t close = findCloser(s, i + run, c, k);
            if (close == npos) continue;
            lit.append(run - k, c);
            flush();
            Style es = st;
            if (c == '~') es.strike = true;
            else if (k == 1) es.italic = true;
            else if (k == 2) es.bold = true;
            else es.bold = es.italic = true;
            parse(s.substr(i + run, close - (i + run)), es, link, depth + 1);
            i = close + k;
            return true;
        }
        return literal();
    }

    const InlineContext& ctx_;
    std::vector<Span>& out_;
};

Style spaceStyle(const std::vector<Span>& line, const Span* next) {
    Style s;
    if (line.empty() || !next) return s;
    const Style& prev = line.back().style;
    if (prev == next->style) return prev;
    if (prev.bg == next->style.bg) s.bg = prev.bg;
    return s;
}

class Wrapper {
public:
    explicit Wrapper(int width) : width_(std::max(1, width)) {}

    std::vector<std::vector<Span>> run(const std::vector<Span>& spans) {
        for (const auto& sp : spans) {
            const std::string_view t = sp.text;
            size_t chunk = 0, i = 0;
            while (i < t.size()) {
                const char c = t[i];
                if (c == ' ' || c == '\n') {
                    addToWord(t.substr(chunk, i - chunk), sp);
                    flushWord();
                    if (c == ' ') pendingSpace_ = true;
                    else breakLine();
                    chunk = ++i;
                } else {
                    ++i;
                }
            }
            addToWord(t.substr(chunk), sp);
        }
        flushWord();
        if (!cur_.empty() || lines_.empty()) lines_.push_back(std::move(cur_));
        return std::move(lines_);
    }

private:
    void addToWord(std::string_view t, const Span& src) {
        if (t.empty()) return;
        appendSpan(word_, t, src.style, src.link);
        wordW_ += displayWidth(t);
    }

    void breakLine() {
        lines_.push_back(std::move(cur_));
        cur_.clear();
        curW_ = 0;
    }

    void flushWord() {
        if (word_.empty()) return;
        const bool space = pendingSpace_ && curW_ > 0;
        if (curW_ > 0 && curW_ + (space ? 1 : 0) + wordW_ > width_) breakLine();
        if (wordW_ > width_) {
            for (const auto& piece : word_) {
                size_t i = 0;
                while (i < piece.text.size()) {
                    const size_t st = i;
                    const int cw = cpWidth(decodeUtf8(piece.text, i));
                    if (curW_ > 0 && curW_ + cw > width_) breakLine();
                    appendSpan(cur_, std::string_view(piece.text).substr(st, i - st), piece.style, piece.link);
                    curW_ += cw;
                }
            }
        } else {
            if (pendingSpace_ && curW_ > 0) {
                const bool sameLink = cur_.back().link == word_.front().link;
                appendSpan(cur_, " ", spaceStyle(cur_, &word_.front()), sameLink ? word_.front().link : std::string());
                ++curW_;
            }
            for (auto& piece : word_) appendSpan(cur_, piece.text, piece.style, piece.link);
            curW_ += wordW_;
        }
        pendingSpace_ = false;
        word_.clear();
        wordW_ = 0;
    }

    int width_;
    std::vector<std::vector<Span>> lines_;
    std::vector<Span> cur_, word_;
    int curW_ = 0, wordW_ = 0;
    bool pendingSpace_ = false;
};

}  // namespace

std::vector<Span> parseInline(std::string_view text, const Style& base, const InlineContext& ctx) {
    std::vector<Span> out;
    Parser(ctx, out).parse(text, base, {});
    return out;
}

std::vector<std::vector<Span>> wrapSpans(const std::vector<Span>& spans, int width) {
    return Wrapper(width).run(spans);
}

std::vector<std::vector<Span>> hardWrapSpans(const std::vector<Span>& spans, int width) {
    width = std::max(1, width);
    std::vector<std::vector<Span>> lines(1);
    int w = 0;
    for (const auto& sp : spans) {
        size_t i = 0;
        while (i < sp.text.size()) {
            const size_t st = i;
            const int cw = cpWidth(decodeUtf8(sp.text, i));
            if (w > 0 && w + cw > width) {
                lines.emplace_back();
                w = 0;
            }
            appendSpan(lines.back(), std::string_view(sp.text).substr(st, i - st), sp.style, sp.link);
            w += cw;
        }
    }
    return lines;
}

int spansWidth(const std::vector<Span>& spans) {
    int w = 0;
    for (const auto& s : spans) w += displayWidth(s.text);
    return w;
}

}  // namespace catm
