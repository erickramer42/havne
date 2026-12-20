#ifndef ECUIO_TESTS_SIM_KEY_H
#define ECUIO_TESTS_SIM_KEY_H

#include "../../../core/src/sim/sim_security.h"

#include <cstdint>
#include <vector>

inline std::vector<uint8_t> key_for(uint8_t level)
{
    const ecuio_sim_security_level* l = ecuio_sim_security_find(level);
    std::vector<uint8_t> req = {0x27, static_cast<uint8_t>(level + 1)};
    req.resize(2u + l->bytes);
    ecuio_sim_security_key(l->seed, l->bytes, req.data() + 2);
    return req;
}

#endif
