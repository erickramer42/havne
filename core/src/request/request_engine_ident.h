// File/layer: core/src/request/request_engine_ident.h | internal, not ABI-exported;
//             a part of the request engine, included by
//             request_engine.h, whose description covers it
// Identification (ADR-0021): the list each channel asks, the VIN rule,
// the replies' text and the channel's report.
// C++17, Qt-free, no platform headers.
// Testing: UNIT: RequestEngineTest (test_obd2), CoreTest (test_core);
//          HARNESS: each transport's identification cases

#ifndef ECUIO_REQUEST_ENGINE_IDENT_H
#define ECUIO_REQUEST_ENGINE_IDENT_H

#include "hex.h"
#include "request_engine_state.h"

/* What identification asks each channel's ECU (ADR-0021), in this
 * order: SAE J1979 Service 09's vehicle information (the VIN, the
 * calibration IDs and their verification numbers, the ECU's name), then
 * ISO 14229-1's identification DIDs (Annex C: part, software and
 * hardware numbers, the supplier, the serial, the VIN again as F190).
 * The name is what the activity log shows beside the value. */
struct ecuio_ident_request {
    uint8_t bytes[3];
    uint8_t len;
    const char* name;
};

constexpr ecuio_ident_request ECUIO_IDENT_REQUESTS[] = {
    {{0x09, 0x02, 0x00}, 2, "VIN"},
    {{0x09, 0x04, 0x00}, 2, "CALID"},
    {{0x09, 0x06, 0x00}, 2, "CVN"},
    {{0x09, 0x0A, 0x00}, 2, "ECU name"},
    {{0x22, 0xF1, 0x87}, 3, "part number"},
    {{0x22, 0xF1, 0x88}, 3, "software number"},
    {{0x22, 0xF1, 0x89}, 3, "software version"},
    {{0x22, 0xF1, 0x8A}, 3, "supplier"},
    {{0x22, 0xF1, 0x8C}, 3, "ECU serial"},
    {{0x22, 0xF1, 0x90}, 3, "VIN (F190)"},
    {{0x22, 0xF1, 0x91}, 3, "hardware number"},
    {{0x22, 0xF1, 0x94}, 3, "supplier software number"},
    {{0x22, 0xF1, 0x95}, 3, "supplier software version"},
};
constexpr uint32_t ECUIO_IDENT_COUNT =
    sizeof(ECUIO_IDENT_REQUESTS) / sizeof(ECUIO_IDENT_REQUESTS[0]);
static_assert(ECUIO_IDENT_COUNT <= ECUIO_IDENTITY_MAX_ITEMS,
              "the identification list must fit the report");

/* The reply's data starts here for both services: after 49 <item> and
 * the item count, or after 62 <DID high> <DID low>. */
constexpr uint16_t ECUIO_IDENT_DATA_OFFSET = 3;

/* A report's VIN (ADR-0027) and whether it is in: 09 02's
 * answer, else 22 F190's, each kept to its ASCII letters and digits in
 * upper case and taken only at 17 of them. F190's is in only once 09 02
 * has an outcome, since 09 02 still out could answer one of its own. */
struct ecuio_ident_vin {
    char text[ECUIO_VIN_TEXT_LEN];
    bool in;
};

bool ecuio_ident_item_vin(const ecuio_identity_item_t& it,
                          char (&out)[ECUIO_VIN_TEXT_LEN]);

bool ecuio_ident_item_is_vin(const ecuio_identity_item_t& it);

ecuio_ident_vin ecuio_identity_vin_of(const ecuio_channel_identity_t& id);

/* Identification (ADR-0021): gives every channel the list to ask, each
 * item once, through the one-shot slot ahead of the scan. Idempotent:
 * a channel already holding the list keeps its answers. */
void ecuio_engine_identify(ecuio_request_engine* e);

/* The next unasked item of channel c, in list order, but OBD's services
 * when skip_obd; -1 when none. */
int32_t ecuio_engine_ident_next(const ecuio_request_engine* e,
                                uint32_t c, bool skip_obd = false);

/* An identification reply's data as the report shows it
 * (ecuio_identity_item_t::text): ASCII when every byte is printable or
 * padding, the printable runs joined by ", " and trailing blanks
 * dropped; else hex pairs. Writes at most cap bytes, NUL included, cut
 * at a whole pair; cap is at least 1. Returns the text's length. */
uint8_t ecuio_identity_format(const uint8_t* data, uint32_t len,
                              char* out, uint32_t cap);

/* Settles the item channel c has out: answered, with the reply's data
 * (the whole frame, from which the text is taken past the header),
 * refused with its code, or unanswered. */
void ecuio_engine_ident_settle(ecuio_request_engine* e, uint32_t c,
                               uint8_t outcome, uint8_t nrc,
                               const uint8_t* data, uint16_t len);

/* What channel c's ECU has said it is, for
 * ecuio_session_get_channel_identity; the driver adds the channel's
 * rx_id. Complete once every item has an outcome; the VIN flagged as
 * soon as ecuio_identity_vin_of has it in. */
void ecuio_engine_identity(const ecuio_request_engine* e, uint32_t c,
                           ecuio_channel_identity_t* out);

#endif
