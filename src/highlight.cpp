#include "highlight.hpp"

#include <algorithm>
#include <set>
#include <string>

#include "util.hpp"

namespace catm {
namespace {

enum class Mode { Generic, Yaml, Diff, Markdown };

struct LangDef {
    Mode mode = Mode::Generic;
    std::set<std::string> keywords, types;
    std::vector<std::string> lineComments;
    std::string blockOpen, blockClose;
    std::string quotes;
    bool caseInsensitive = false;
    bool commentNeedsSpace = false;  // '#' comments only after whitespace (shell, yaml)
    bool dollarVars = false;
    bool preproc = false;
    bool keyStrings = false;  // JSON: string followed by ':' is a key
    bool atVars = false;      // SQL @var
    bool powershell = false;
    bool verbatimStrings = false;  // C# @"..." / $"..."
    bool multilineBacktick = false;
};

std::set<std::string> words(std::string_view list) {
    std::set<std::string> out;
    size_t i = 0;
    while (i < list.size()) {
        size_t e = list.find(' ', i);
        if (e == std::string_view::npos) e = list.size();
        if (e > i) out.insert(std::string(list.substr(i, e - i)));
        i = e + 1;
    }
    return out;
}

const LangDef* findLang(std::string_view name) {
    static const auto defs = [] {
        std::vector<std::pair<std::vector<std::string>, LangDef>> v;
        {
            LangDef d;
            d.keywords = words(
                "abstract as base break case catch checked class const continue default delegate do else enum event explicit "
                "extern finally fixed for foreach goto if implicit in interface internal is lock namespace new operator out "
                "override params private protected public readonly ref return sealed sizeof stackalloc static struct switch "
                "this throw try typeof unchecked unsafe using virtual volatile while var async await record init get set "
                "yield where when with required partial true false null");
            d.types = words(
                "bool byte char decimal double float int long object sbyte short string uint ulong ushort void dynamic nint "
                "nuint");
            d.lineComments = {"//"};
            d.blockOpen = "/*";
            d.blockClose = "*/";
            d.quotes = "\"'";
            d.verbatimStrings = true;
            v.push_back({{"cs", "csharp", "c#"}, d});
        }
        {
            LangDef d;
            d.keywords = words(
                "alignas alignof auto break case catch class const constexpr continue decltype default delete do else enum "
                "explicit extern for friend goto if inline namespace new noexcept operator private protected public register "
                "return sizeof static static_assert struct switch template this throw try typedef typename union using "
                "virtual volatile while override final nullptr true false NULL");
            d.types = words(
                "bool char double float int long short signed unsigned void size_t int8_t int16_t int32_t int64_t uint8_t "
                "uint16_t uint32_t uint64_t string wchar_t");
            d.lineComments = {"//"};
            d.blockOpen = "/*";
            d.blockClose = "*/";
            d.quotes = "\"'";
            d.preproc = true;
            v.push_back({{"c", "cpp", "c++", "cc", "cxx", "h", "hpp"}, d});
        }
        {
            LangDef d;
            d.keywords = words(
                "abstract as async await break case catch class const continue debugger declare default delete do else enum "
                "export extends false finally for from function get if implements import in instanceof interface let module "
                "namespace new null of private protected public readonly return set static super switch this throw true try "
                "type typeof undefined var void while with yield");
            d.types = words("any boolean number string symbol never unknown object bigint");
            d.lineComments = {"//"};
            d.blockOpen = "/*";
            d.blockClose = "*/";
            d.quotes = "\"'`";
            d.multilineBacktick = true;
            v.push_back({{"ts", "typescript", "tsx", "js", "javascript", "jsx", "mjs", "cjs"}, d});
        }
        {
            LangDef d;
            d.keywords = words("true false null");
            d.quotes = "\"";
            d.keyStrings = true;
            d.lineComments = {"//"};
            d.blockOpen = "/*";
            d.blockClose = "*/";
            v.push_back({{"json", "jsonc"}, d});
        }
        {
            LangDef d;
            d.caseInsensitive = true;
            d.keywords = words(
                "select from where and or not in is null like between join inner outer left right full cross on as group by "
                "order having insert into values update set delete create alter drop table index view database schema "
                "primary key foreign references constraint default unique distinct top limit offset union all exists case "
                "when then else end begin commit rollback transaction declare exec execute procedure function returns "
                "return if while with cte over partition asc desc truncate grant revoke use go identity cascade check");
            d.types = words(
                "int bigint smallint tinyint bit decimal numeric float real money varchar nvarchar char nchar text ntext "
                "date datetime datetime2 time uniqueidentifier varbinary binary xml");
            d.lineComments = {"--"};
            d.blockOpen = "/*";
            d.blockClose = "*/";
            d.quotes = "'\"";
            d.atVars = true;
            v.push_back({{"sql", "tsql", "mysql", "pgsql"}, d});
        }
        {
            LangDef d;
            d.mode = Mode::Yaml;
            d.keywords = words("true false null yes no on off");
            d.lineComments = {"#"};
            d.commentNeedsSpace = true;
            d.quotes = "\"'";
            v.push_back({{"yaml", "yml"}, d});
        }
        {
            LangDef d;
            d.powershell = true;
            d.caseInsensitive = true;
            d.keywords = words(
                "begin break catch class continue data do dynamicparam else elseif end exit filter finally for foreach from "
                "function if in param process return switch throw trap try until using var while workflow $true $false "
                "$null");
            d.lineComments = {"#"};
            d.blockOpen = "<#";
            d.blockClose = "#>";
            d.quotes = "\"'";
            d.dollarVars = true;
            d.commentNeedsSpace = true;
            v.push_back({{"powershell", "ps1", "pwsh", "ps"}, d});
        }
        {
            LangDef d;
            d.keywords = words(
                "if then else elif fi for while until do done case esac in function return exit local export readonly "
                "declare set unset shift break continue select time trap source alias");
            d.lineComments = {"#"};
            d.commentNeedsSpace = true;
            d.quotes = "\"'";
            d.dollarVars = true;
            v.push_back({{"bash", "sh", "shell", "zsh", "console"}, d});
        }
        {
            LangDef d;
            d.mode = Mode::Diff;
            v.push_back({{"diff", "patch"}, d});
        }
        {
            LangDef d;
            d.mode = Mode::Markdown;
            v.push_back({{"md", "markdown"}, d});
        }
        return v;
    }();
    const std::string n = toLower(name);
    for (const auto& [names, def] : defs) {
        if (std::find(names.begin(), names.end(), n) != names.end()) return &def;
    }
    return nullptr;
}

bool isIdentStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool isIdentChar(char c) { return isIdentStart(c) || (c >= '0' && c <= '9'); }
bool isDigit(char c) { return c >= '0' && c <= '9'; }

class LangHighlighter final : public Highlighter {
public:
    LangHighlighter(const LangDef& d, const Theme& t) : d_(d), t_(t) {}

    std::vector<Span> highlight(std::string_view line) override {
        std::vector<Span> out;
        if (d_.mode == Mode::Diff) return diffLine(line);
        if (d_.mode == Mode::Markdown) return markdownLine(line);
        scan(line, out);
        return out;
    }

private:
    Style styleFor(Role r) const {
        Style s;
        s.fg = t_.syn(r);
        if (r == Role::Comment) s.italic = true;
        return s;
    }

    static void push(std::vector<Span>& out, std::string_view text, const Style& st) {
        if (text.empty()) return;
        if (!out.empty() && out.back().style == st) out.back().text.append(text);
        else out.push_back(Span{std::string(text), st, {}});
    }

    std::vector<Span> diffLine(std::string_view l) const {
        std::vector<Span> out;
        Style st;
        if (l.rfind("+++", 0) == 0 || l.rfind("---", 0) == 0 || l.rfind("diff ", 0) == 0 || l.rfind("index ", 0) == 0) {
            st = styleFor(Role::Meta);
            st.bold = true;
        } else if (l.rfind("@@", 0) == 0) {
            st = styleFor(Role::Meta);
        } else if (!l.empty() && l[0] == '+') {
            st = styleFor(Role::Add);
        } else if (!l.empty() && l[0] == '-') {
            st = styleFor(Role::Del);
        }
        push(out, l, st);
        return out;
    }

    std::vector<Span> markdownLine(std::string_view l) {
        std::vector<Span> out;
        std::string_view t = ltrim(l);
        if (t.rfind("```", 0) == 0 || t.rfind("~~~", 0) == 0) {
            inFence_ = !inFence_;
            push(out, l, styleFor(Role::Comment));
        } else if (inFence_) {
            push(out, l, styleFor(Role::String));
        } else if (!t.empty() && t[0] == '#') {
            Style s = styleFor(Role::Keyword);
            s.bold = true;
            push(out, l, s);
        } else if (!t.empty() && t[0] == '>') {
            push(out, l, styleFor(Role::Comment));
        } else if (t.size() > 1 && (t[0] == '-' || t[0] == '*' || t[0] == '+') && t[1] == ' ') {
            push(out, l.substr(0, l.size() - t.size() + 1), styleFor(Role::Function));
            push(out, t.substr(1), Style{});
        } else {
            push(out, l, Style{});
        }
        return out;
    }

    bool matchAt(std::string_view s, size_t i, const std::string& m) const {
        if (m.empty() || i + m.size() > s.size()) return false;
        return s.compare(i, m.size(), m) == 0;
    }

    bool isKeyword(const std::string& w, const std::set<std::string>& set) const {
        return set.count(d_.caseInsensitive ? toLower(w) : w) != 0;
    }

    void scan(std::string_view s, std::vector<Span>& out) {
        const size_t n = s.size();
        size_t i = 0;
        std::string plain;
        auto flushPlain = [&] {
            push(out, plain, Style{});
            plain.clear();
        };
        auto emit = [&](std::string_view text, Role r) {
            flushPlain();
            push(out, text, styleFor(r));
        };

        if (inBlock_) {
            size_t e = s.find(d_.blockClose);
            if (e == std::string_view::npos) {
                emit(s, Role::Comment);
                return;
            }
            emit(s.substr(0, e + d_.blockClose.size()), Role::Comment);
            i = e + d_.blockClose.size();
            inBlock_ = false;
        } else if (stringQuote_ != 0) {
            i = scanString(s, 0, stringQuote_, false, out, plain, true);
        }

        if (d_.mode == Mode::Yaml && i == 0) i = yamlKey(s, out);

        while (i < n) {
            const char c = s[i];
            if (c == ' ') {
                plain += c;
                ++i;
                continue;
            }
            // comments
            if (!d_.blockOpen.empty() && matchAt(s, i, d_.blockOpen)) {
                size_t e = s.find(d_.blockClose, i + d_.blockOpen.size());
                if (e == std::string_view::npos) {
                    inBlock_ = true;
                    emit(s.substr(i), Role::Comment);
                    return;
                }
                emit(s.substr(i, e + d_.blockClose.size() - i), Role::Comment);
                i = e + d_.blockClose.size();
                continue;
            }
            bool lineComment = false;
            for (const auto& lc : d_.lineComments) {
                if (matchAt(s, i, lc) && (!d_.commentNeedsSpace || i == 0 || s[i - 1] == ' ')) lineComment = true;
            }
            if (lineComment) {
                emit(s.substr(i), Role::Comment);
                return;
            }
            // strings
            size_t quotePos = i;
            bool verbatim = false;
            if (d_.verbatimStrings && (c == '@' || c == '$')) {
                size_t j = i;
                while (j < n && (s[j] == '@' || s[j] == '$')) {
                    verbatim = verbatim || s[j] == '@';
                    ++j;
                }
                if (j < n && s[j] == '"') quotePos = j;
            }
            if (d_.quotes.find(s[quotePos]) != std::string::npos && (quotePos != i || (c != '@' && c != '$'))) {
                flushPlain();
                i = scanString(s, quotePos, s[quotePos], verbatim, out, plain, false, i);
                continue;
            }
            if (d_.preproc && c == '#' && trim(s.substr(0, i)).empty()) {
                size_t e = i + 1;
                while (e < n && isIdentChar(s[e])) ++e;
                emit(s.substr(i, e - i), Role::Meta);
                i = e;
                continue;
            }
            if (d_.dollarVars && c == '$') {
                size_t e = i + 1;
                if (e < n && s[e] == '{') {
                    size_t cl = s.find('}', e);
                    e = cl == std::string_view::npos ? n : cl + 1;
                } else if (e < n && s[e] == '(') {
                    e = i + 2;
                    emit(s.substr(i, 2), Role::Variable);
                    i = e;
                    continue;
                } else {
                    while (e < n && (isIdentChar(s[e]) || (s[e] == '?' && e == i + 1))) ++e;
                }
                emit(s.substr(i, e - i), Role::Variable);
                i = e;
                continue;
            }
            if (d_.atVars && c == '@') {
                size_t e = i + 1;
                while (e < n && (isIdentChar(s[e]) || s[e] == '@')) ++e;
                emit(s.substr(i, e - i), Role::Variable);
                i = e;
                continue;
            }
            if (d_.powershell && c == '-' && i + 1 < n && isIdentStart(s[i + 1]) && (i == 0 || s[i - 1] == ' ')) {
                size_t e = i + 1;
                while (e < n && isIdentChar(s[e])) ++e;
                emit(s.substr(i, e - i), Role::Type);
                i = e;
                continue;
            }
            if (isDigit(c) || (c == '.' && i + 1 < n && isDigit(s[i + 1]) && (i == 0 || !isIdentChar(s[i - 1])))) {
                if (i > 0 && isIdentChar(s[i - 1])) {
                    plain += c;
                    ++i;
                    continue;
                }
                size_t e = i + 1;
                while (e < n && (isIdentChar(s[e]) || s[e] == '.')) ++e;
                emit(s.substr(i, e - i), Role::Number);
                i = e;
                continue;
            }
            if (isIdentStart(c)) {
                size_t e = i + 1;
                while (e < n && (isIdentChar(s[e]) || (d_.powershell && s[e] == '-' && e + 1 < n && isIdentStart(s[e + 1])))) ++e;
                const std::string w(s.substr(i, e - i));
                size_t k = e;
                while (k < n && s[k] == ' ') ++k;
                if (isKeyword(w, d_.keywords)) emit(w, Role::Keyword);
                else if (isKeyword(w, d_.types)) emit(w, Role::Type);
                else if (d_.powershell && w.find('-') != std::string::npos) emit(w, Role::Function);
                else if (k < n && s[k] == '(' && !d_.keyStrings) emit(w, Role::Function);
                else plain += w;
                i = e;
                continue;
            }
            plain += c;
            ++i;
            // multi-byte continuation bytes are copied verbatim by the loop above
        }
        flushPlain();
    }

    // Scans a string starting at `quotePos` (or continuing a multi-line string when `cont`).
    // Returns the index after the string; sets stringQuote_ if it continues on the next line.
    size_t scanString(std::string_view s, size_t quotePos, char q, bool verbatim, std::vector<Span>& out,
                      std::string& plain, bool cont, size_t startPos = std::string::npos) {
        const size_t n = s.size();
        const size_t begin = cont ? 0 : (startPos == std::string::npos ? quotePos : startPos);
        size_t j = cont ? 0 : quotePos + 1;
        bool closed = false;
        while (j < n) {
            if (!verbatim && s[j] == '\\') {
                j += 2;
                continue;
            }
            if (s[j] == q) {
                if (verbatim && j + 1 < n && s[j + 1] == q) {
                    j += 2;
                    continue;
                }
                ++j;
                closed = true;
                break;
            }
            ++j;
        }
        if (j > n) j = n;
        stringQuote_ = (!closed && q == '`' && d_.multilineBacktick) ? q : 0;
        std::string_view text = s.substr(begin, j - begin);
        Role role = Role::String;
        if (closed && d_.keyStrings) {
            size_t k = j;
            while (k < n && s[k] == ' ') ++k;
            if (k < n && s[k] == ':') role = Role::Key;
        }
        push(out, plain, Style{});
        plain.clear();
        push(out, text, styleFor(role));
        return j;
    }

    size_t yamlKey(std::string_view s, std::vector<Span>& out) {
        size_t i = 0;
        while (i < s.size() && s[i] == ' ') ++i;
        size_t start = i;
        if (i + 1 < s.size() && s[i] == '-' && s[i + 1] == ' ') {
            i += 2;
            while (i < s.size() && s[i] == ' ') ++i;
        }
        size_t k = i;
        while (k < s.size() && s[k] != ':' && s[k] != '#' && s[k] != '"' && s[k] != '\'') ++k;
        if (k > i && k < s.size() && s[k] == ':' && (k + 1 == s.size() || s[k + 1] == ' ')) {
            push(out, s.substr(0, i), Style{});
            push(out, s.substr(i, k - i), styleFor(Role::Key));
            push(out, ":", Style{});
            return k + 1;
        }
        (void)start;
        return 0;
    }

    const LangDef& d_;
    const Theme& t_;
    bool inBlock_ = false;
    bool inFence_ = false;
    char stringQuote_ = 0;
};

}  // namespace

std::unique_ptr<Highlighter> Highlighter::create(std::string_view lang, const Theme& theme) {
    const LangDef* d = findLang(lang);
    if (!d) return nullptr;
    return std::make_unique<LangHighlighter>(*d, theme);
}

}  // namespace catm
