#ifndef ECUIO_PLUGIN_KLINE_H
#define ECUIO_PLUGIN_KLINE_H

#include "memory_map.h"

#include <cstdint>
#include <string>

namespace ecuio_plugin_loader {

struct kline_ecu {
    std::string id;
    uint8_t address = 0;
    uint32_t framing = ecuio_kline::kFramingIso14230;
    uint8_t session = 0;
    uint8_t rate_byte = 0;
    uint32_t rate = 0;
    bool has_engine = false;
    uint8_t engine_service = 0;
    uint16_t engine_id = 0;
    uint8_t engine_offset = 0;
    uint8_t engine_bytes = 0;
    bool has_codes = false;
    uint8_t codes_status = 0;
    uint16_t codes_group = 0;
    uint8_t codes_width = 0;
    bool has_dynamic_id = false;
    uint8_t dynamic_id = 0;
};

}

#endif
