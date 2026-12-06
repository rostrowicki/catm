#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "renderer.hpp"
#include "util.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#include <shellapi.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace {

constexpr const char* kVersion = "0.1.0";

constexpr const char* kUsage =
    "Usage: catm [options] [file ...]\n"
    "\n"
    "Developer-oriented Markdown highlighter. Reads stdin when no file is given or for '-'.\n"
    "\n"
    "Options:\n"
    "  --theme <name>             Built-in theme: default, gruvbox, nord, dracula, catppuccin,\n"
    "                             solarized-dark, solarized-light\n"
    "  --color <auto|always|never>  Colour mode (default auto: only when stdout is a TTY)\n"
    "  --no-color                 Disable all styling (also: NO_COLOR environment variable)\n"
    "  --width <n>                Override terminal width\n"
    "  --wrap <on|off>            Wrap long lines and code blocks (default: on for prose, off for code)\n"
    "  --plain-code               Emit code blocks without badge, border or gutter\n"
    "  --icons <auto|unicode|ascii|none>  Icon set for semantic banners (default auto)\n"
    "  --help, --version\n"
    "\n"
    "Exit codes: 0 success, 1 file/IO error, 2 usage error.\n";

struct Config {
    std::vector<std::string> files;
    std::string theme = "default";
    std::string color = "auto";
    bool noColor = false;
    int width = 0;
    std::optional<bool> wrap;
    bool plainCode = false;
    std::string icons = "auto";
    bool help = false;
    bool version = false;
};

int usageError(const std::string& msg) {
    std::fprintf(stderr, "catm: %s\nTry 'catm --help' for usage.\n", msg.c_str());
    return 2;
}

bool getEnv(const char* name, std::string& out) {
    const char* v = std::getenv(name);
    if (!v || !*v) return false;
    out = v;
    return true;
}

bool isNumber(const std::string& s, int& out) {
    if (s.empty() || s.size() > 6) return false;
    int n = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        n = n * 10 + (c - '0');
    }
    out = n;
    return true;
}

// -------------------------------------------------------------- platform

#ifdef _WIN32
std::vector<std::string> utf8Args() {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> args;
    for (int i = 1; argv && i < argc; ++i) {
        int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
        std::string s(static_cast<size_t>(n > 0 ? n - 1 : 0), '\0');
        if (n > 1) WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, s.data(), n, nullptr, nullptr);
        args.push_back(std::move(s));
    }
    if (argv) LocalFree(argv);
    return args;
}

struct ConsoleState {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    UINT cp = 0;
    bool isConsole = false;
    bool vtOk = true;
};
ConsoleState g_console;

void restoreConsole() {
    if (g_console.isConsole) {
        SetConsoleMode(g_console.out, g_console.mode);
        SetConsoleOutputCP(g_console.cp);
    }
}

void initPlatform() {
    g_console.isConsole = GetConsoleMode(g_console.out, &g_console.mode) != 0;
    if (g_console.isConsole) {
        g_console.cp = GetConsoleOutputCP();
        SetConsoleOutputCP(CP_UTF8);
        g_console.vtOk = SetConsoleMode(g_console.out, g_console.mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
        std::atexit(restoreConsole);
    }
    _setmode(_fileno(stdin), _O_BINARY);
}

bool stdoutIsTty() { return g_console.isConsole; }
bool stdinIsTty() { return _isatty(_fileno(stdin)) != 0; }
bool vtSupported() { return g_console.vtOk; }

int terminalWidth() {
    for (DWORD h : {STD_OUTPUT_HANDLE, STD_ERROR_HANDLE}) {
        CONSOLE_SCREEN_BUFFER_INFO info;
        if (GetConsoleScreenBufferInfo(GetStdHandle(h), &info)) return info.srWindow.Right - info.srWindow.Left + 1;
    }
    return 0;
}

bool writeStdout(std::string_view s) {
    while (!s.empty()) {
        DWORD written = 0;
        if (!WriteFile(g_console.out, s.data(), static_cast<DWORD>(std::min<size_t>(s.size(), 1u << 20)), &written, nullptr) ||
            written == 0)
            return false;
        s.remove_prefix(written);
    }
    return true;
}
#else
std::vector<std::string> utf8Args(int argc, char** argv) {
    return std::vector<std::string>(argv + 1, argv + argc);
}
void initPlatform() {}
bool stdoutIsTty() { return isatty(STDOUT_FILENO) != 0; }
bool stdinIsTty() { return isatty(STDIN_FILENO) != 0; }
bool vtSupported() { return true; }
int terminalWidth() {
    for (int fd : {STDOUT_FILENO, STDERR_FILENO}) {
        winsize ws{};
        if (ioctl(fd, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) return ws.ws_col;
    }
    return 0;
}
bool writeStdout(std::string_view s) { return std::fwrite(s.data(), 1, s.size(), stdout) == s.size(); }
#endif

catm::ColorDepth detectDepth() {
    std::string v;
    if (getEnv("COLORTERM", v) && (v.find("truecolor") != std::string::npos || v.find("24bit") != std::string::npos))
        return catm::ColorDepth::TrueColor;
    if (getEnv("WT_SESSION", v)) return catm::ColorDepth::TrueColor;
    if (getEnv("TERM", v)) {
        if (v.find("256color") != std::string::npos) return catm::ColorDepth::Ansi256;
        if (v == "dumb") return catm::ColorDepth::Ansi16;
        return catm::ColorDepth::Ansi16;
    }
#ifdef _WIN32
    return catm::ColorDepth::TrueColor;
#else
    return catm::ColorDepth::Ansi16;
#endif
}

// ------------------------------------------------------------------- CLI

// Returns 0 on success, otherwise the exit code to terminate with.
int parseArgs(const std::vector<std::string>& args, Config& cfg) {
    for (size_t i = 0; i < args.size(); ++i) {
        std::string a = args[i];
        if (a == "--") {
            for (size_t j = i + 1; j < args.size(); ++j) cfg.files.push_back(args[j]);
            break;
        }
        if (a == "-" || a.empty() || a[0] != '-') {
            cfg.files.push_back(a);
            continue;
        }
        std::string name = a, value;
        bool hasValue = false;
        if (a.rfind("--", 0) == 0) {
            const size_t eq = a.find('=');
            if (eq != std::string::npos) {
                name = a.substr(0, eq);
                value = a.substr(eq + 1);
                hasValue = true;
            }
        }
        auto need = [&]() -> bool {
            if (hasValue) return true;
            if (i + 1 >= args.size()) return false;
            value = args[++i];
            return true;
        };

        if (name == "--help") cfg.help = true;
        else if (name == "--version") cfg.version = true;
        else if (name == "--no-color") cfg.noColor = true;
        else if (name == "--plain-code") cfg.plainCode = true;
        else if (name == "--theme" || name == "--color" || name == "--width" || name == "--wrap" || name == "--icons") {
            if (!need()) return usageError("option '" + name + "' requires a value");
            if (name == "--theme") {
                cfg.theme = value;
            } else if (name == "--color") {
                if (value != "auto" && value != "always" && value != "never")
                    return usageError("invalid value '" + value + "' for --color (auto, always, never)");
                cfg.color = value;
            } else if (name == "--width") {
                int w = 0;
                if (!isNumber(value, w) || w < 1) return usageError("invalid value '" + value + "' for --width");
                cfg.width = w;
            } else if (name == "--wrap") {
                if (value != "on" && value != "off") return usageError("invalid value '" + value + "' for --wrap (on, off)");
                cfg.wrap = value == "on";
            } else {
                if (value != "auto" && value != "unicode" && value != "ascii" && value != "none")
                    return usageError("invalid value '" + value + "' for --icons (auto, unicode, ascii, none)");
                cfg.icons = value;
            }
        } else if (name == "--watch" || name == "--analysis" || name == "--toc" || name == "--fold-level") {
            return usageError("option '" + name + "' is not supported in this version");
        } else {
            return usageError("unknown option '" + name + "'");
        }
    }
    return 0;
}

struct Context {
    catm::RenderOptions options;
    bool outputFailed = false;
    bool multiple = false;
};

// Streams one input through the renderer. Returns false on a read error.
bool renderStream(std::istream& in, const std::string& name, size_t index, Context& ctx) {
    catm::Renderer r(ctx.options, [&](std::string_view chunk) {
        if (!ctx.outputFailed && !writeStdout(chunk)) ctx.outputFailed = true;
    });
    if (ctx.multiple) r.fileHeader(name, index == 0);
    std::string line;
    while (!ctx.outputFailed && std::getline(in, line)) {
        r.feedLine(line);
        if (in.rdbuf()->in_avail() <= 0) r.flush();
    }
    r.finish();
    return !in.bad();
}

}  // namespace

#ifdef _WIN32
int main() {
    const std::vector<std::string> args = utf8Args();
#else
int main(int argc, char** argv) {
    const std::vector<std::string> args = utf8Args(argc, argv);
#endif
    initPlatform();

    Config cfg;
    if (int rc = parseArgs(args, cfg)) return rc;
    if (cfg.help) {
        writeStdout(kUsage);
        return 0;
    }
    if (cfg.version) {
        writeStdout(std::string("catm ") + kVersion + "\n");
        return 0;
    }

    const catm::Theme* theme = catm::findTheme(cfg.theme);
    if (!theme) {
        if (cfg.theme.find_first_of("/\\.") != std::string::npos)
            return usageError("custom theme files are not supported in this version: '" + cfg.theme + "'");
        std::string names;
        for (const auto& n : catm::themeNames()) names += (names.empty() ? "" : ", ") + n;
        return usageError("unknown theme '" + cfg.theme + "' (available: " + names + ")");
    }

    const bool tty = stdoutIsTty();
    std::string env;
    bool color = !cfg.noColor && !getEnv("NO_COLOR", env);
    if (color) color = cfg.color == "always" || (cfg.color == "auto" && tty && vtSupported());

    Context ctx;
    catm::RenderOptions& o = ctx.options;
    o.theme = theme;
    o.depth = color ? detectDepth() : catm::ColorDepth::None;
    o.osc8 = color && (getEnv("WT_SESSION", env) || getEnv("TERM_PROGRAM", env) || getEnv("VTE_VERSION", env));
    o.wrap = cfg.wrap;
    o.plainCode = cfg.plainCode || !tty;
    if (cfg.icons == "ascii") o.icons = catm::IconSet::Ascii;
    else if (cfg.icons == "none") o.icons = catm::IconSet::None;
    else if (cfg.icons == "auto" && getEnv("TERM", env) && env == "linux") o.icons = catm::IconSet::Ascii;
    else o.icons = catm::IconSet::Unicode;

    int width = cfg.width;
    if (width <= 0 && getEnv("FZF_PREVIEW_COLUMNS", env)) {
        int w = 0;
        if (isNumber(env, w) && w > 0) width = w;
    }
    if (width <= 0) width = terminalWidth();
    o.width = width > 0 ? width : 80;

    std::vector<std::string> inputs = cfg.files;
    if (inputs.empty()) {
        if (stdinIsTty()) return usageError("no input files (stdin is a terminal)");
        inputs.push_back("-");
    }
    ctx.multiple = inputs.size() > 1;

    int exitCode = 0;
    for (size_t i = 0; i < inputs.size() && !ctx.outputFailed; ++i) {
        const std::string& path = inputs[i];
        if (path == "-") {
            std::ios::sync_with_stdio(false);
            if (!renderStream(std::cin, "<stdin>", i, ctx)) {
                std::fprintf(stderr, "catm: <stdin>: read error\n");
                exitCode = 1;
            }
            continue;
        }
        const std::filesystem::path fsPath = std::filesystem::u8path(path);
        std::error_code ec;
        if (std::filesystem::is_directory(fsPath, ec)) {
            std::fprintf(stderr, "catm: %s: is a directory\n", path.c_str());
            exitCode = 1;
            continue;
        }
        std::ifstream f(fsPath, std::ios::binary);
        if (!f) {
            std::fprintf(stderr, "catm: %s: cannot open file (%s)\n", path.c_str(),
                         ec ? ec.message().c_str() : std::strerror(errno));
            exitCode = 1;
            continue;
        }
        if (!renderStream(f, path, i, ctx)) {
            std::fprintf(stderr, "catm: %s: read error\n", path.c_str());
            exitCode = 1;
        }
    }
    return exitCode;
}
