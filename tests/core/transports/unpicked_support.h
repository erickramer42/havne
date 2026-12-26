#pragma once

#include <gtest/gtest.h>

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/profile.h"
#include "../../car_sized_set.h"
#include "../../fakes/fake_ecus.h"

#include <cstdint>

struct CheckEvery {
    explicit CheckEvery(int64_t ms)
    {
        ecuio_set_unpicked_check_ms(static_cast<uint32_t>(ms));
    }
    ~CheckEvery() { ecuio_set_unpicked_check_ms(0); }
    CheckEvery(const CheckEvery&) = delete;
    CheckEvery& operator=(const CheckEvery&) = delete;
};

struct CarProfile {
    const char* name;
    explicit CarProfile(const char* n) : name(n)
    {
        EXPECT_EQ(ecuio_profile_register(n, car_sized::set(), nullptr),
                  ECUIO_OK);
    }
    ~CarProfile() { EXPECT_EQ(ecuio_profile_unregister(name), ECUIO_OK); }
    CarProfile(const CarProfile&) = delete;
    CarProfile& operator=(const CarProfile&) = delete;
};

struct ModuleDids {
    explicit ModuleDids(const char* spec)
    {
        EXPECT_TRUE(fake_ecu::set_module_dids(spec));
    }
    ~ModuleDids() { fake_ecu::set_module_dids(nullptr); }
    ModuleDids(const ModuleDids&) = delete;
    ModuleDids& operator=(const ModuleDids&) = delete;
};

inline bool items_settled(ecuio_session_t* s)
{
    for (uint32_t c = 0; c < 2; ++c) {
        ecuio_channel_identity_t id{};
        ecuio_channel_diagnostics_t diag{};
        ecuio_channel_support_t sup{};
        if (ecuio_session_get_channel_support(s, c, &sup) == ECUIO_OK &&
            (sup.flags & ECUIO_SUPPORT_CLOSED) != 0) {
            continue;
        }
        if (ecuio_session_get_channel_identity(s, c, &id) != ECUIO_OK ||
            ecuio_session_get_channel_diagnostics(s, c, &diag) != ECUIO_OK ||
            (id.flags & ECUIO_IDENTITY_COMPLETE) == 0 ||
            (diag.flags & ECUIO_DIAG_COMPLETE) == 0) {
            return false;
        }
    }
    return true;
}
