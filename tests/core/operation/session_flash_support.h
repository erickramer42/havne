#ifndef ECUIO_TESTS_SESSION_FLASH_SUPPORT_H
#define ECUIO_TESTS_SESSION_FLASH_SUPPORT_H

#include "../../dump_file_support.h"
#include "../plugin/plugin_flash_support.h"
#include "session_operation_support.h"

#include "../../../core/src/consent_gate.h"
#include "../../../core/src/operation/operation_journal.h"
#include "../../../core/src/sha256.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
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
    f.map.flash = R"({"kind": "flash", "address": "00080000", )"
                  R"("bytes": 65536, "erase_unit": 4096})";
    f.sectors = R"([{"address": "00080000", "bytes": 4096}, )"
                R"({"address": "00081000", "bytes": 4096}])";
    return f;
}

inline conversation_test::Made flash_made(const Flash& f = sim_flash(),
                                          const GuestShape& guest = {})
{
    conversation_test::Made m = session_operation::made(guest);
    m.operations = f.json();
    m.memory = f.map.json();
    m.files_extra = R"(, "code.bin": {"kind": "bin", "base64": ")" +
                    conversation_test::base64(f.images[0].blob) + "\"}";
    return m;
}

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
    m.memory = f.map.json();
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

inline ecuio_status_t recover(Bench& b, const char* copy = nullptr,
                              uint32_t flags = 0)
{
    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_RECOVER | flags);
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
    const Bytes wake = {0x10, 0x01};
    size_t at = b.sent.size() < 2 ? 0 : b.sent.size() - 2;
    while (at > 0 && b.sent[at] == kCodesRead) {
        --at;
    }
    while (at > 0 && b.sent[at] == wake && b.sent[at - 1] == wake) {
        --at;
    }
    const bool reset =
        at > 0 && b.sent[at] == wake && b.sent[at - 1] == Bytes{0x11, 0x01};
    return b.sent.size() < 2 ? Bytes{} : b.sent[reset ? at - 1 : at];
}

inline void bound(Flash& f, const char* did = "D220",
                  const char* value = "4841564E4553494D2D48572D30303031")
{
    f.map.did = did;
    f.map.values = std::string("[\"") + value + "\"]";
}

inline Flash identified_flash()
{
    Flash f = sim_flash();
    bound(f);
    f.op_extra = R"(, "leave": "reset", "ident": [)"
                 R"({"did": "D220", "role": "hardware"}, )"
                 R"({"did": "D2FF", "role": "software"}])";
    return f;
}

inline std::string journal_file(const Bench& b, const char* vin = "")
{
    std::ifstream in(
        ecuio_operation::journal_path(b.folder.str(), 0x7E8,
                                      ecuio_operation::journal_key(vin)),
        std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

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
    return ecuio_operation::journal_judge(b.folder.str(), 0x7E8).found;
}

inline ecuio_dump_file::record unbound_record()
{
    ecuio_dump_file::record r = dump_file_test::record_of();
    r.idents[1].did = 0xD222;
    return r;
}

inline std::string
copy_of(Bench& b, const Bytes& bytes,
        const std::function<void(ecuio_dump_file::record&)>& change = {},
        ecuio_dump_file::record r = unbound_record())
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

inline std::string sha_of(const Bytes& bytes)
{
    return ecuio_sha256::hex_of(bytes.data(), bytes.size());
}

inline ecuio_status_t flash_file(Bench& b, const std::string& path,
                                 const std::string& sha256,
                                 uint32_t flags = kFlags,
                                 const char* own = nullptr,
                                 const char* own_sha256 = nullptr)
{
    const ecuio_operation_request_t q = request(flags);
    return ecuio_session_operation_flash_file(b.s, &q, b.folder.str().c_str(),
                                              path.c_str(), sha256.c_str(),
                                              own, own_sha256);
}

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

inline Bench::Script parked_speeds()
{
    return [](const Bytes& q, size_t, Answer* a) {
        if (q == Bytes{0x01, 0x0C} || q == Bytes{0x01, 0x0D}) {
            a->frames = {q[1] == 0x0C ? Bytes{0x41, 0x0C, 0x00, 0x00}
                                      : Bytes{0x41, 0x0D, 0x00}};
            return true;
        }
        return false;
    };
}

inline void put_journal(const Bench& b, const std::string& text,
                        const std::string& vin = {})
{
    std::ofstream(ecuio_operation::journal_path(
                      b.folder.str(), 0x7E8, ecuio_operation::journal_key(vin)),
                  std::ios::binary)
        << text;
}

inline void put_journal(const Bench& b, const ecuio_operation::journal_head& h,
                        const ecuio_operation::journal_mark& m)
{
    put_journal(b, ecuio_operation::journal_text(h, m), h.vin);
}

inline void identified(Bench& b, const char* vin,
                       uint8_t outcome = ECUIO_IDENTITY_REFUSED,
                       uint32_t channel = 0)
{
    const std::lock_guard<std::mutex> lock(b.s->support_mutex);
    ASSERT_GT(b.s->support_count, 0u);
    if (channel >= b.s->support_count) {
        b.s->support.resize(channel + 1);
        b.s->identity.resize(channel + 1);
        b.s->diagnostics.resize(channel + 1);
        b.s->support_count = channel + 1;
    }
    ecuio_channel_identity_t& id = b.s->identity[channel];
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

inline ecuio_operation::journal_record
record_after(const ecuio_sim_flash_faults& faults, const Flash& f = sim_flash(),
             const char* vin = nullptr)
{
    Bench b;
    arm(b, faults);
    b.start(flash_made(f));
    if (vin != nullptr) {
        identified(b, vin);
    }
    EXPECT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << v.words;
    ecuio_operation::journal_record j;
    std::string why;
    EXPECT_EQ(ecuio_operation::journal_load(
                  b.folder.str(), 0x7E8, &j, &why,
                  ecuio_operation::journal_key(vin != nullptr ? vin : "")),
              ecuio_operation::journal_found::unfinished)
        << why;
    return j;
}

inline void reconnect(Bench& b, const ecuio_operation::journal_record& j,
                      uint32_t erased, ecuio_sim_flash_faults faults = {},
                      const Flash& f = sim_flash(), const char* store = nullptr)
{
    b.journals = true;
    put_journal(b, j.head, j.mark);
    faults.boot = true;
    faults.boot_erased = erased;
    arm(b, faults);
    b.start(flash_made(f), ECUIO_ENGINE_PDU_MAX, store);
}

inline Flash kernel_flash()
{
    Flash f = sim_flash();
    bound(f);
    f.helper = true;
    f.k = session_operation::sim_kernel();
    f.map.extra = R"(, "erase_record": "address_size")";
    f.op_extra = R"(, "leave": "functional_reset", )"
                 R"("ident": [{"did": "D220", "role": "hardware"}])";
    return f;
}

inline conversation_test::Made kernel_flash_made(const Flash& f = kernel_flash())
{
    conversation_test::Made m = flash_made(f);
    m.files_extra += R"(, "kernel.bin": {"kind": "bin", "base64": ")" +
                     conversation_test::base64(f.k.blob) + "\"}";
    return m;
}

inline uint32_t ident_of(const ecuio_operation_state_t& v)
{
    return v.checks & (ECUIO_OPERATION_CHECK_IDENT_MATCHED |
                       ECUIO_OPERATION_CHECK_IDENT_UNCHECKED);
}
} // namespace session_flash

#endif
