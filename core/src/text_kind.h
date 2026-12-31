#ifndef ECUIO_TEXT_KIND_H
#define ECUIO_TEXT_KIND_H

#include "ecuio/signals.h"

#include <cstdint>

constexpr bool ecuio_is_text_kind(uint8_t kind)
{
    return kind == ECUIO_VALUE_TEXT || kind == ECUIO_VALUE_HEX;
}

#endif
