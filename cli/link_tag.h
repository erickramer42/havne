#ifndef HAVNE_CLI_LINK_TAG_H
#define HAVNE_CLI_LINK_TAG_H

#include <cstdint>

namespace cli {

constexpr uint32_t kReparseNameSurrogate = 0x20000000u;

inline bool reparse_tag_is_link(uint32_t tag)
{
    return (tag & kReparseNameSurrogate) != 0;
}

}

#endif
