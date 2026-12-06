#pragma once
#include <cstddef>
#include <string>
#include <string_view>

namespace catm {

// Decodes one code point and advances i. Invalid input yields U+FFFD and consumes one byte.
char32_t decodeUtf8(std::string_view s, size_t& i);
void appendUtf8(std::string& out, char32_t cp);

// Returns valid UTF-8 with control and bidi-override characters replaced by U+FFFD
// and tabs expanded to the next tab stop.
std::string sanitizeLine(std::string_view line, int tabWidth = 4);

int cpWidth(char32_t cp);
int displayWidth(std::string_view s);

std::string_view trim(std::string_view s);
std::string_view ltrim(std::string_view s);
std::string toLower(std::string_view s);

}  // namespace catm
