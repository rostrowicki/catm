#pragma once
#include <memory>
#include <string_view>
#include <vector>

#include "style.hpp"

namespace catm {

// Line-oriented tokenizer for the MVP language set. Keeps multi-line state (block comments).
class Highlighter {
public:
    // Returns a highlighter for the language, or nullptr when the language is not supported.
    static std::unique_ptr<Highlighter> create(std::string_view lang, const Theme& theme);

    virtual ~Highlighter() = default;
    virtual std::vector<Span> highlight(std::string_view line) = 0;
};

}  // namespace catm
