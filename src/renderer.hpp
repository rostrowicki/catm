#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "highlight.hpp"
#include "inline.hpp"
#include "style.hpp"

namespace catm {

enum class IconSet { Unicode, Ascii, None };

struct RenderOptions {
    int width = 80;
    ColorDepth depth = ColorDepth::None;
    bool osc8 = false;
    std::optional<bool> wrap;  // unset: wrap prose, do not wrap code
    bool plainCode = false;    // no badge / border / gutter around code blocks
    IconSet icons = IconSet::Unicode;
    const Theme* theme = nullptr;  // defaults to the Default theme
};

enum class Semantic { None, Findings, Questions, Risks, Decisions, OutOfScope, Plan };

// Matches heading text (without '#') against the semantic heading table.
Semantic matchSemantic(std::string_view headingText);

// Streaming Markdown renderer: feed lines, output is delivered to the sink in chunks.
class Renderer {
public:
    using Sink = std::function<void(std::string_view)>;

    Renderer(const RenderOptions& options, Sink sink);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    void fileHeader(std::string_view name, bool first);
    void feedLine(std::string_view rawLine);  // line without terminator
    void finish();                            // flushes pending blocks and the sink
    void flush();                             // writes buffered output without ending blocks

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Convenience wrapper: renders a whole document to a string.
std::string renderToString(std::string_view markdown, const RenderOptions& options);

}  // namespace catm
