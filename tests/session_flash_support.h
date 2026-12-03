#ifndef ECUIO_TESTS_SESSION_FLASH_SUPPORT_H
#define ECUIO_TESTS_SESSION_FLASH_SUPPORT_H

#include "dump_file_support.h"
#include "plugin_flash_support.h"
#include "session_operation_support.h"

#include "../core/src/consent_gate.h"
#include "../core/src/operation_journal.h"

#include <ecuio/internal.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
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

inline ecuio_status_t start(Bench& b, const char* copy = nullptr,
                            uint32_t flags = 0)
{
    const ecuio_operation_request_t q = request(
        kFlags | flags | (copy == nullptr ? ECUIO_OPERATION_OWN_RESTORE : 0u));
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

inline Bytes leave_of(const Bench& b)
{
    EXPECT_GE(b.sent.size(), 2u);
    EXPECT_EQ(b.sent.back(), kCodesRead) << "the codes after the leave";
    return b.sent.size() < 2 ? Bytes{} : b.sent[b.sent.size() - 2];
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

inline std::string journal_at(const Bench& b)
{
    std::string found;
    std::error_code ec;
    for (const auto& e :
         std::filesystem::directory_iterator(b.folder.path, ec)) {
        const std::string name = e.path().filename().u8string();
        if (name.rfind("000007E8", 0) == 0 && name.size() > 13 &&
            name.compare(name.size() - 13, 13, ".havnejournal") == 0) {
            EXPECT_TRUE(found.empty()) << found << " and " << name;
            found = b.folder.str() + "/" + name;
        }
    }
    return found;
}

inline std::string journal_file(const Bench& b)
{
    std::ifstream in(journal_at(b), std::ios::binary);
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

inline std::string
copy_of(Bench& b, const Bytes& bytes,
        const std::function<void(ecuio_dump_file::record&)>& change = {},
        ecuio_dump_file::record r = dump_file_test::record_of())
{
    ecuio_dump_file::range code;
    code.name = "code";
    code.step = ECUIO_DUMP_STEP_UPLOAD;
    code.session = ECUIO_DUMP_SESSION_PROGRAMMING;
    code.address = kCode;
    code.bytes = bytes.size();
    r.ranges = {code};
    r.plugin_id = "talker";
    r.operation = "dump-code";
    r.utc = static_cast<uint64_t>(std::time(nullptr));
    std::memcpy(r.fingerprint, b.s->conversation->fingerprint,
                sizeof r.fingerprint);
    if (change) {
        change(r);
    }
    const std::string file =
        ecuio_dump_file::build(r, bytes.data(), bytes.size());
    const std::string name = dump_file_test::name_for(file);
    std::ofstream(b.folder.str() + "/" + name, std::ios::binary) << file;
    return name;
}

inline std::string raw_of(Bench& b, const Bytes& bytes,
                          const char* name = "image.bin")
{
    const std::string path = b.folder.str() + "/" + name;
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    return path;
}

inline ecuio_status_t restore(Bench& b, const std::string& image,
                              const char* current = nullptr,
                              uint32_t flags = kFlags)
{
    const ecuio_operation_request_t q = request(flags);
    return ecuio_session_operation_restore(b.s, &q, b.folder.str().c_str(),
                                           image.c_str(), current);
}

/* A bus a car may be on: consent applied, the test door shut */
struct CarLink {
    explicit CarLink(Bench& b)
    {
        b.s->consent_applied = true;
        g_ecuio_conversation_door.store(false);
    }
    ~CarLink() { g_ecuio_conversation_door.store(true); }
    CarLink(const CarLink&) = delete;
    CarLink& operator=(const CarLink&) = delete;
};

inline ecuio_module_recovery_t recovery_of(const Bench& b, uint32_t channel = 0)
{
    ecuio_module_recovery_t r{};
    r.struct_size = sizeof r;
    EXPECT_EQ(ecuio_session_get_module_recovery(b.s, channel, &r), ECUIO_OK);
    return r;
}

inline ecuio_sim_flash_faults silent()
{
    ecuio_sim_flash_faults f;
    f.silent = true;
    return f;
}

inline void put_journal(const Bench& b, const std::string& text,
                        uint64_t vehicle = 0)
{
    std::ofstream(ecuio_operation::journal_path(b.folder.str(), 0x7E8, vehicle),
                  std::ios::binary | std::ios::trunc)
        << text;
}

inline void put_journal(const Bench& b, const ecuio_operation::journal_head& h,
                        const ecuio_operation::journal_mark& m)
{
    put_journal(b, ecuio_operation::journal_text(h, m), h.vehicle);
}

inline uint32_t ident_of(const ecuio_operation_state_t& v)
{
    return v.checks & (ECUIO_OPERATION_CHECK_IDENT_MATCHED |
                       ECUIO_OPERATION_CHECK_IDENT_UNCHECKED);
}

/* The session's identification of the car: a VIN, or 09 02's outcome */
inline void identified(Bench& b, const char* vin,
                       uint8_t outcome = ECUIO_IDENTITY_REFUSED)
{
    const std::lock_guard<std::mutex> lock(b.s->support_mutex);
    ASSERT_GT(b.s->support_count, 0u);
    ecuio_channel_identity_t& id = b.s->identity[0];
    id = ecuio_channel_identity_t{};
    id.flags = ECUIO_IDENTITY_COMPLETE;
    id.items = 1;
    ecuio_identity_item_t& it = id.list[0];
    it.request[0] = 0x09;
    it.request[1] = 0x02;
    it.length = 2;
    if (vin == nullptr) {
        it.outcome = outcome;
        it.nrc = outcome == ECUIO_IDENTITY_REFUSED ? 0x12 : 0;
        return;
    }
    id.flags |= ECUIO_IDENTITY_VIN;
    it.outcome = ECUIO_IDENTITY_ANSWERED;
    std::snprintf(it.text, sizeof it.text, "%s", vin);
    it.text_length = static_cast<uint8_t>(std::strlen(it.text));
}

inline void same_folder(Bench& next, const Bench& first)
{
    next.folder.path = first.folder.path;
    next.journals = true;
}

} // namespace session_flash

#endif
