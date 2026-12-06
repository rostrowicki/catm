#pragma once
#include <string_view>
#include <vector>

#include "style.hpp"

namespace catm {

struct InlineContext {
    const Theme* theme = nullptr;
    bool osc8 = false;
};

// Parses inline Markdown. A '\n' in the input is treated as a hard line break.
std::vector<Span> parseInline(std::string_view text, const Style& base, const InlineContext& ctx);

// Word-wraps spans to the given width (>= 1). Words longer than the width are split.
std::vector<std::vector<Span>> wrapSpans(const std::vector<Span>& spans, int width);

// Splits spans at exactly `width` cells, preserving whitespace (used for code).
std::vector<std::vector<Span>> hardWrapSpans(const std::vector<Span>& spans, int width);

int spansWidth(const std::vector<Span>& spans);

}  // namespace catm
