#ifndef ECUIO_TESTS_SESSION_FLASH_SUPPORT_H
#define ECUIO_TESTS_SESSION_FLASH_SUPPORT_H

#include "plugin_flash_support.h"
#include "session_operation_support.h"

#include "../core/src/operation_journal.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

namespace session_flash {

using namespace session_operation;
using flash_test::Flash;

constexpr uint32_t kCode = ECUIO_SIM_MEMORY_CODE_ADDRESS;
constexpr uint32_t kSector = ECUIO_SIM_FLASH_SECTOR_BYTES;

/* Two sectors of the sim's code region; the first holds what the module
 * holds already, the second a made-up image */
inline Bytes image_two_sectors()
{
    Bytes b(2 * kSector);
    for (uint32_t i = 0; i < kSector; ++i) {
        b[i] = ecuio_sim_memory_fill(kCode + i);
        b[kSector + i] = static_cast<uint8_t>(i * 37 + 3);
    }
    return b;
}

inline Flash sim_flash()
{
    Flash f;
    f.images[0].blob = image_two_sectors();
    f.sectors = R"([{"address": "00080000", "bytes": 4096}, )"
                R"({"address": "00081000", "bytes": 4096}])";
    return f;
}

inline conversation_test::Made flash_made(const Flash& f = sim_flash())
{
    conversation_test::Made m = made();
    m.operations = f.json();
    m.files_extra = R"(, "code.bin": {"kind": "bin", "base64": ")" +
                    conversation_test::base64(f.images[0].blob) + "\"}";
    return m;
}

/* The sim's flash that also restores; with no bins, it only restores */
inline Flash restoring_flash(bool bins = true)
{
    Flash f = sim_flash();
    f.flash_extra = R"(, "restore": true)";
    f.images[0].bin = bins;
    return f;
}

inline conversation_test::Made restore_made(bool bins = true)
{
    const Flash f = restoring_flash(bins);
    if (bins) {
        return flash_made(f);
    }
    conversation_test::Made m = made();
    m.operations = f.json();
    return m;
}

inline void arm(Bench& b, const ecuio_sim_flash_faults& faults = {})
{
    ASSERT_TRUE(ecuio_sim_flash_arm(b.node.s.flash, b.node.s.memory, faults));
}

constexpr uint32_t kFlags =
    ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_BATTERY_SUPPORT;

inline ecuio_status_t start(Bench& b, const char* copy = nullptr)
{
    const ecuio_operation_request_t q =
        request(kFlags | (copy == nullptr ? ECUIO_OPERATION_OWN_RESTORE : 0u));
    return ecuio_session_operation_start_from(b.s, &q, b.folder.str().c_str(),
                                              copy);
}

inline size_t count_routine(const Bench& b, uint16_t id)
{
    size_t n = 0;
    for (const Bytes& q : b.sent) {
        n += q.size() >= 4 && q[0] == 0x31 && q[1] == 0x01 &&
                     q[2] == static_cast<uint8_t>(id >> 8) &&
                     q[3] == static_cast<uint8_t>(id)
                 ? 1u
                 : 0u;
    }
    return n;
}

/* The flash's plan reading the sim's hardware DID and one it lacks */
inline Flash identified_flash()
{
    Flash f = sim_flash();
    f.op_extra = R"(, "leave": "reset", "ident": [)"
                 R"({"did": "D220", "role": "hardware"}, )"
                 R"({"did": "D2FF", "role": "software"}])";
    return f;
}

inline std::string journal_file(const Bench& b)
{
    std::ifstream in(ecuio_operation::journal_path(b.folder.str(), 0x7E8),
                     std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

/* What the journal says the sim's hardware DID answered */
inline std::string hardware_line()
{
    std::string hex;
    for (const char c : std::string(ECUIO_SIM_HARDWARE_TEXT)) {
        char two[3];
        std::snprintf(two, sizeof two, "%02X", static_cast<unsigned char>(c));
        hex += two;
    }
    return R"({"did": "D220", "role": "hardware", "hex": ")" + hex + "\"}";
}

inline ecuio_operation::journal_found journal_of(const Bench& b)
{
    std::string why;
    return ecuio_operation::journal_find(b.folder.str(), 0x7E8, &why);
}

} // namespace session_flash

#endif
