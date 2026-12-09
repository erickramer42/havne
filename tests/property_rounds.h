#pragma once

#include <cstdint>
#include <cstdlib>

inline uint32_t property_rounds(uint32_t base)
{
    const char* text = std::getenv("ECUIO_PROPERTY_SCALE");
    const long scale = text != nullptr ? std::strtol(text, nullptr, 10) : 1;
    return scale > 1 ? base * static_cast<uint32_t>(scale > 1000 ? 1000 : scale)
                     : base;
}
