#include <cstddef>
#include <cstdint>
#include <string_view>

#include "renderer.hpp"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    catm::RenderOptions o;
    o.width = 60;
    o.depth = catm::ColorDepth::TrueColor;
    o.osc8 = true;
    catm::renderToString(std::string_view(reinterpret_cast<const char*>(data), size), o);
    o.plainCode = true;
    o.wrap = true;
    o.depth = catm::ColorDepth::None;
    catm::renderToString(std::string_view(reinterpret_cast<const char*>(data), size), o);
    return 0;
}
