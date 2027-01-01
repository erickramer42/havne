#ifndef ECUIO_FIELD_END_H
#define ECUIO_FIELD_END_H

#include "ecuio/signals.h"

#include <cstdint>

inline uint32_t ecuio_field_lead_bits(uint8_t byte_order, uint8_t bit_offset)
{
    return byte_order == ECUIO_BYTE_ORDER_BE_BITS ? 7u - (bit_offset & 7u)
                                                  : uint32_t{bit_offset};
}

inline uint32_t ecuio_field_bytes(uint8_t byte_order, uint8_t bit_offset,
                                  uint32_t bit_length)
{
    return (ecuio_field_lead_bits(byte_order, bit_offset) + bit_length + 7u) /
           8u;
}

// trap: a bit run's bit_offset is its top bit's number, so bit_offset + bit_length is no end for it
inline uint32_t ecuio_numeric_field_end(const ecuio_signal_def_t& d)
{
    return uint32_t{d.start_byte} +
           ecuio_field_bytes(d.byte_order, d.bit_offset, d.bit_length);
}

#endif
