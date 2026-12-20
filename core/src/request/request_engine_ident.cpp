#include "request_engine.h"

bool ecuio_ident_item_vin(const ecuio_identity_item_t& it,
                          char (&out)[ECUIO_VIN_TEXT_LEN])
{
    if (it.outcome != ECUIO_IDENTITY_ANSWERED) {
        return false;
    }
    char vin[ECUIO_VIN_TEXT_LEN];
    uint32_t n = 0;
    for (uint32_t k = 0; k < it.text_length && k < ECUIO_IDENTITY_TEXT_LEN;
         ++k) {
        char c = it.text[k];
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        } else if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) {
            continue;
        }
        if (n == ECUIO_VIN_TEXT_LEN - 1) {
            return false;
        }
        vin[n++] = c;
    }
    if (n != ECUIO_VIN_TEXT_LEN - 1) {
        return false;
    }
    vin[n] = '\0';
    std::memcpy(out, vin, sizeof vin);
    return true;
}

bool ecuio_ident_item_is_vin(const ecuio_identity_item_t& it)
{
    return (it.length == 2 && it.request[0] == 0x09 && it.request[1] == 0x02) ||
           (it.length == 3 && it.request[0] == 0x22 && it.request[1] == 0xF1 &&
            it.request[2] == 0x90);
}

ecuio_ident_vin ecuio_identity_vin_of(const ecuio_channel_identity_t& id)
{
    ecuio_ident_vin v{};
    char from_service09[ECUIO_VIN_TEXT_LEN] = "";
    char from_f190[ECUIO_VIN_TEXT_LEN] = "";
    bool service09_out = false;
    const uint32_t items = id.items < ECUIO_IDENTITY_MAX_ITEMS
                               ? id.items
                               : ECUIO_IDENTITY_MAX_ITEMS;
    for (uint32_t i = 0; i < items; ++i) {
        const ecuio_identity_item_t& it = id.list[i];
        if (it.length == 2 && it.request[0] == 0x09 && it.request[1] == 0x02) {
            service09_out = it.outcome == ECUIO_IDENTITY_UNASKED;
            (void)ecuio_ident_item_vin(it, from_service09);
        } else if (it.length == 3 && it.request[0] == 0x22 &&
                   it.request[1] == 0xF1 && it.request[2] == 0x90) {
            (void)ecuio_ident_item_vin(it, from_f190);
        }
    }
    if (from_service09[0] != '\0') {
        std::memcpy(v.text, from_service09, sizeof v.text);
        v.in = true;
    } else if (from_f190[0] != '\0') {
        std::memcpy(v.text, from_f190, sizeof v.text);
        v.in = !service09_out;
    }
    return v;
}

void ecuio_engine_identify(ecuio_request_engine* e)
{
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        ecuio_engine_channel& ch = e->chans[c];
        if (ch.ident_count > 0 || ch.no_reads) {
            continue;
        }
        for (uint32_t i = 0; i < ECUIO_IDENT_COUNT; ++i) {
            ecuio_identity_item_t& it = ch.ident[i];
            it = ecuio_identity_item_t{};
            const ecuio_ident_request& q = ECUIO_IDENT_REQUESTS[i];
            for (uint8_t k = 0; k < q.len; ++k) {
                it.request[k] = q.bytes[k];
            }
            it.length = q.len;
        }
        ch.ident_count = ECUIO_IDENT_COUNT;
        ch.ident_pending = ECUIO_IDENT_COUNT;
        ch.obd_leave = true;
    }
}

int32_t ecuio_engine_ident_next(const ecuio_request_engine* e,
                                uint32_t c, bool skip_obd)
{
    const ecuio_engine_channel& ch = e->chans[c];
    for (uint32_t i = 0; i < ch.ident_count; ++i) {
        if (ch.ident[i].outcome == ECUIO_IDENTITY_UNASKED &&
            !(skip_obd && ecuio_engine_obd_service(ch.ident[i].request[0]))) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

uint8_t ecuio_identity_format(const uint8_t* data, uint32_t len,
                              char* out, uint32_t cap)
{
    bool printable = false;
    bool ascii = true;
    for (uint32_t i = 0; i < len; ++i) {
        if (data[i] >= 0x20 && data[i] <= 0x7E) {
            printable = true;
        } else if (data[i] != 0x00 && data[i] != 0xFF) {
            ascii = false;
        }
    }
    uint32_t w = 0;
    const uint32_t room = cap - 1;
    if (ascii && printable) {
        bool started = false;
        bool gap = false;
        for (uint32_t i = 0; i < len; ++i) {
            const uint8_t b = data[i];
            if (b < 0x20 || b > 0x7E) {
                gap = true;
                continue;
            }
            if (started && gap) {
                if (w + 2 > room) {
                    break;
                }
                out[w++] = ',';
                out[w++] = ' ';
            }
            if (w + 1 > room) {
                break;
            }
            out[w++] = static_cast<char>(b);
            started = true;
            gap = false;
        }
        while (w > 0 && (out[w - 1] == ' ' || out[w - 1] == ',')) {
            --w;
        }
    } else {
        for (uint32_t i = 0; i < len; ++i) {
            const uint32_t need = (w == 0) ? 2u : 3u;
            if (w + need > room) {
                break;
            }
            if (w > 0) {
                out[w++] = ' ';
            }
            out[w++] = ecuio_hex::digit(data[i] >> 4);
            out[w++] = ecuio_hex::digit(data[i]);
        }
    }
    out[w] = '\0';
    return static_cast<uint8_t>(w);
}

void ecuio_engine_ident_settle(ecuio_request_engine* e, uint32_t c,
                               uint8_t outcome, uint8_t nrc,
                               const uint8_t* data, uint16_t len)
{
    ecuio_engine_channel& ch = e->chans[c];
    ecuio_identity_item_t& it = ch.ident[ch.ident_index];
    const bool same = it.outcome == ECUIO_IDENTITY_UNANSWERED &&
                      outcome == ECUIO_IDENTITY_UNANSWERED;
    ch.identifying = false;
    it.outcome = outcome;
    it.nrc = nrc;
    it.text[0] = '\0';
    it.text_length = 0;
    if (outcome == ECUIO_IDENTITY_ANSWERED && len > ECUIO_IDENT_DATA_OFFSET) {
        it.text_length = ecuio_identity_format(
            data + ECUIO_IDENT_DATA_OFFSET,
            static_cast<uint32_t>(len - ECUIO_IDENT_DATA_OFFSET),
            it.text, sizeof(it.text));
    }
    if (ch.ident_pending > 0) {
        --ch.ident_pending;
    }
    ch.ident_generation += same ? 0u : 1u;
}

void ecuio_engine_identity(const ecuio_request_engine* e, uint32_t c,
                           ecuio_channel_identity_t* out)
{
    const ecuio_engine_channel& ch = e->chans[c];
    *out = ecuio_channel_identity_t{};
    out->generation = ch.ident_generation;
    out->items = ch.ident_count;
    bool complete = ch.ident_count > 0;
    for (uint32_t i = 0; i < ch.ident_count; ++i) {
        out->list[i] = ch.ident[i];
        complete = complete && ch.ident[i].outcome != ECUIO_IDENTITY_UNASKED;
    }
    if (complete) {
        out->flags |= ECUIO_IDENTITY_COMPLETE;
    }
    if (ecuio_identity_vin_of(*out).in) {
        out->flags |= ECUIO_IDENTITY_VIN;
    }
}
