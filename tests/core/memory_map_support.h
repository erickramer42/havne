#ifndef ECUIO_TESTS_MEMORY_MAP_SUPPORT_H
#define ECUIO_TESTS_MEMORY_MAP_SUPPORT_H

#include "../../core/src/memory_map.h"

#include <cstdint>

namespace memory_test {

inline ecuio_operation::memory_map sim_map(uint64_t erase_unit = 256)
{
    ecuio_operation::memory_map m;
    m.id = "pcm-map";
    m.did = 0xD221;
    m.erases = {0xFF00};
    m.ranges = {{ECUIO_MEMORY_BOOT, 0x0007F000, 0x1000, 0, ""},
                {ECUIO_MEMORY_FLASH, 0x00080000, 0x00080000, erase_unit, ""},
                {ECUIO_MEMORY_RAM, 0x00F00000, 0x4000, 0, ""}};
    return m;
}

inline void bind_map(ecuio_operation::plan& p, uint64_t erase_unit = 256)
{
    p.has_map = true;
    p.memory = sim_map(erase_unit);
}

}

#endif
