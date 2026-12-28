
#ifndef ECUIO_TESTS_SIM_MEMORY_SUPPORT_H
#define ECUIO_TESTS_SIM_MEMORY_SUPPORT_H

#include "ecuio/internal.h"
#include "ecuio/sim.h"
#include "../../fakes/fake_ecus.h"
#include "sim/sim_ecu.h"
#include "sim/sim_memory.h"
#include "sim_gateway_support.h"
#include "sim_key.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace sim_memory_test {
using Bytes = std::vector<uint8_t>;
using ::key_for;
using sim_gateway_test::Sim;

inline constexpr uint32_t kBase = ECUIO_SIM_MEMORY_ADDRESS;
inline constexpr uint32_t kSize = ECUIO_SIM_MEMORY_BYTES;
inline constexpr uint32_t kCode = ECUIO_SIM_MEMORY_CODE_ADDRESS;
inline constexpr uint32_t kVinAt = ECUIO_SIM_MEMORY_VIN_ADDRESS;

inline Bytes read_of(uint64_t address, uint64_t size, int a = 4, int s = 2)
{
    Bytes req = {0x23, static_cast<uint8_t>((s << 4) | a)};
    for (int i = a - 1; i >= 0; --i) {
        req.push_back(static_cast<uint8_t>(address >> (8 * i)));
    }
    for (int i = s - 1; i >= 0; --i) {
        req.push_back(static_cast<uint8_t>(size >> (8 * i)));
    }
    return req;
}

inline Bytes upload_of(uint64_t address, uint64_t size, int a = 4, int s = 4)
{
    Bytes req = read_of(address, size, a, s);
    req[0] = 0x35;
    req.insert(req.begin() + 1, 0x00);
    return req;
}

inline Bytes download_of(uint64_t address, uint64_t size)
{
    Bytes req = upload_of(address, size);
    req[0] = 0x34;
    return req;
}

inline Bytes data_of(uint32_t address, uint32_t size, const char* vin)
{
    ecuio_sim_memory m;
    m.vin = vin;
    Bytes want = {0x63};
    for (uint32_t i = 0; i < size; ++i) {
        want.push_back(ecuio_sim_memory_byte(m, address + i));
    }
    return want;
}

inline Bytes nrc(uint8_t service, uint8_t code)
{
    return Bytes{0x7F, service, code};
}

struct Ecu {
    ecuio_sim_memory m;
    ecuio_sim_security s;
    bool extended = true;

    Ecu()
    {
        m.vin = ECUIO_SIM_DEFAULT_VIN;
        s.unlocked = 0x01;
    }

    Bytes ask(const Bytes& req)
    {
        std::vector<uint8_t> out(ECUIO_SIM_MEMORY_REPLY_MAX + 8, 0xEE);
        const uint32_t n = ecuio_sim_memory_answer(
            m, s, extended, req.data(), static_cast<uint32_t>(req.size()),
            out.data());
        EXPECT_LE(n, ECUIO_SIM_MEMORY_REPLY_MAX);
        EXPECT_EQ(out[ECUIO_SIM_MEMORY_REPLY_MAX], 0xEE) << "wrote past out";
        return Bytes(out.begin(), out.begin() + n);
    }
};

inline const Bytes kEntered = {0x50, 0x03, 0x00, 0x32, 0x01, 0xF4};
inline const Bytes kProgramming = {0x50, 0x02, 0x00, 0x32, 0x01, 0xF4};
inline const Bytes kOpened = {0x74, 0x20, 0x04, 0x02};
inline const Bytes kHardware = {0x22, 0xD2, 0x20};
inline const Bytes kSoftware = {0x22, 0xD2, 0x21};
inline const Bytes kNoDid = {0x7F, 0x22, 0x31};

inline Bytes ident_of(uint16_t did, const char* text)
{
    Bytes want = {0x62, static_cast<uint8_t>(did >> 8),
                  static_cast<uint8_t>(did & 0xFF)};
    want.insert(want.end(), text, text + std::strlen(text));
    return want;
}

struct Node {
    ecuio_sim_ecu ecu;
    ecuio_sim_session s;
    int64_t now = 0;
    bool handled = false;

    explicit Node(bool memory = true)
    {
        std::memcpy(ecu.config.vin, ECUIO_SIM_DEFAULT_VIN,
                    sizeof ECUIO_SIM_DEFAULT_VIN);
        s.memory.vin = memory ? ecu.config.vin : nullptr;
    }

    Bytes ask(const Bytes& req, bool functional = false)
    {
        std::vector<uint8_t> out(ECUIO_SIM_REPLY_MAX);
        uint32_t n = 0;
        handled = false;
        if (!functional) {
            n = ecuio_sim_session_answer(s, true, true, now, req.data(),
                                         static_cast<uint32_t>(req.size()),
                                         out.data(), &handled);
        }
        if (!handled) {
            n = ecuio_sim_answer(ecu, s, req.data(),
                                 static_cast<uint32_t>(req.size()), functional,
                                 out.data());
        }
        return Bytes(out.begin(), out.begin() + n);
    }

    void unlock()
    {
        ask({0x27, 0x01});
        EXPECT_EQ(ask(key_for(0x01)), (Bytes{0x67, 0x02}));
    }
};

struct Fakes {
    Fakes() { clean(); }
    ~Fakes() { clean(); }
    Fakes(const Fakes&) = delete;
    Fakes& operator=(const Fakes&) = delete;

    static void clean()
    {
        fake_ecu::set_module_dids(nullptr);
        fake_ecu::reset_sessions();
        fake_ecu::reset_security();
        fake_ecu::set_memory_faults(nullptr);
        fake_ecu::security_delay_ms() = 0;
        fake_ecu::security_strict() = false;
    }

    static Bytes ask(uint32_t rx, const Bytes& req)
    {
        std::vector<uint8_t> out(fake_ecu::kReplyMax);
        size_t n = 0;
        if (!fake_ecu::answer_for(rx, req.data(), req.size(), -1, out.data(),
                                  &n)) {
            return Bytes{};
        }
        return Bytes(out.begin(), out.begin() + static_cast<long>(n));
    }
};
} // namespace sim_memory_test

#endif
