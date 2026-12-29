#include "sim_kernel_image.h"
#include "sim_memory_support.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {
using namespace sim_memory_test;

constexpr uint32_t kRam = ECUIO_SIM_KERNEL_RAM_ADDRESS;

struct Loader {
    ecuio_sim_kernel k;
    ecuio_sim_security security;
    bool programming = true;

    Loader()
    {
        k.on = true;
        security.unlocked = 0x01;
    }

    Bytes ask(const Bytes& q)
    {
        uint8_t out[ECUIO_SIM_MEMORY_REPLY_MAX] = {};
        const uint32_t n =
            ecuio_sim_kernel_answer(k, security, programming, q.data(),
                                    static_cast<uint32_t>(q.size()), out);
        return Bytes(out, out + n);
    }
};

Bytes image(uint32_t size)
{
    Bytes b(size);
    EXPECT_EQ(ecuio_sim_kernel_image(b.data(), size), size);
    return b;
}

const Bytes kStart = {0x31, 0x01, 0x02, 0x01};
const Bytes kStarted = {0x71, 0x01, 0x02, 0x01};

uint32_t send(Loader& n, const Bytes& img, uint32_t data_per_block = 1024)
{
    uint32_t blocks = 0;
    uint8_t counter = 1;
    for (size_t at = 0; at < img.size(); at += data_per_block) {
        const size_t len = std::min<size_t>(data_per_block, img.size() - at);
        Bytes q = {0x36, counter};
        q.insert(q.end(), img.begin() + static_cast<long>(at),
                 img.begin() + static_cast<long>(at + len));
        EXPECT_EQ(n.ask(q), (Bytes{0x76, counter})) << blocks;
        ++counter;
        ++blocks;
    }
    return blocks;
}
} // namespace

TEST(SimKernelTest, ADownloadsRefusalsComeInTheirOrder)
{
    Loader n;
    n.programming = false;
    EXPECT_EQ(n.ask({0x34}), nrc(0x34, 0x7F)) << "the session first";
    n.programming = true;
    EXPECT_EQ(n.ask({0x34, 0x00, 0x44}), nrc(0x34, 0x13));
    Bytes q = download_of(kRam, 64);
    q.pop_back();
    EXPECT_EQ(n.ask(q), nrc(0x34, 0x13)) << "not the identifier's";
    Bytes other = download_of(kRam, 64);
    other[1] = 0x11;
    EXPECT_EQ(n.ask(other), nrc(0x34, 0x31)) << "a data format but 00";
    EXPECT_EQ(n.ask(download_of(kRam - 1, 64)), nrc(0x34, 0x31));
    EXPECT_EQ(n.ask(download_of(kRam + 1, ECUIO_SIM_KERNEL_RAM_BYTES)),
              nrc(0x34, 0x31))
        << "its last byte past the window";
    EXPECT_EQ(n.ask(download_of(ECUIO_SIM_MEMORY_ADDRESS, 64)), nrc(0x34, 0x31))
        << "the calibration region is no RAM";
    EXPECT_EQ(n.ask(download_of(kRam, ECUIO_SIM_KERNEL_HEAD)), nrc(0x34, 0x31))
        << "no room past the head";
    n.security.unlocked = 0;
    EXPECT_EQ(n.ask(download_of(kRam, 64)), nrc(0x34, 0x33));
    n.security.unlocked = 1;
    EXPECT_EQ(n.ask(download_of(kRam, ECUIO_SIM_KERNEL_RAM_BYTES))[0], 0x74)
        << "the whole window";
    EXPECT_EQ(n.ask(download_of(kRam, 64)), nrc(0x34, 0x70)) << "one open";
}

TEST(SimKernelTest, ABlocksRefusalsComeInTheirOrder)
{
    Loader n;
    ASSERT_EQ(n.ask(download_of(kRam, 2000))[0], 0x74);
    EXPECT_EQ(n.ask({0x36, 0x01}), nrc(0x36, 0x13)) << "no data";
    Bytes over(ECUIO_SIM_KERNEL_BLOCK + 1, 0x00);
    over[0] = 0x36;
    over[1] = 0x01;
    EXPECT_EQ(n.ask(over), nrc(0x36, 0x13)) << "past the block length";
    Bytes full(ECUIO_SIM_KERNEL_BLOCK, 0x00);
    full[0] = 0x36;
    full[1] = 0x02;
    n.security.unlocked = 0;
    EXPECT_EQ(n.ask(full), nrc(0x36, 0x33));
    n.security.unlocked = 1;
    EXPECT_EQ(n.ask(full), nrc(0x36, 0x73)) << "the first counter is 01";
    full[1] = 0x01;
    EXPECT_EQ(n.ask(full), (Bytes{0x76, 0x01}));
    EXPECT_EQ(n.ask({0x37}), nrc(0x37, 0x24)) << "bytes left";
    Bytes rest(2 + 2000 - 1024 + 1, 0x00);
    rest[0] = 0x36;
    rest[1] = 0x02;
    EXPECT_EQ(n.ask(rest), nrc(0x36, 0x13)) << "past the bytes left";
    rest.pop_back();
    EXPECT_EQ(n.ask(rest), (Bytes{0x76, 0x02}));
    EXPECT_EQ(n.ask({0x37, 0x00}), nrc(0x37, 0x13));
    EXPECT_EQ(n.ask({0x37}), (Bytes{0x77}));
}

TEST(SimKernelTest, AStartsRefusalsComeInTheirOrder)
{
    Loader n;
    n.programming = false;
    EXPECT_EQ(n.ask(kStart), nrc(0x31, 0x7F));
    n.programming = true;
    EXPECT_EQ(n.ask({0x31, 0x01, 0x02}), nrc(0x31, 0x13));
    EXPECT_EQ(n.ask({0x31, 0x03, 0x02, 0x01}), nrc(0x31, 0x12));
    EXPECT_EQ(n.ask({0x31, 0x01, 0xFF, 0x00}), nrc(0x31, 0x31));
    EXPECT_EQ(n.ask({0x31, 0x01, 0x02, 0x01, 0x00}), nrc(0x31, 0x13));
    n.security.unlocked = 0;
    EXPECT_EQ(n.ask(kStart), nrc(0x31, 0x33));
    n.security.unlocked = 1;
    EXPECT_EQ(n.ask(kStart), nrc(0x31, 0x24)) << "nothing downloaded";
    ASSERT_EQ(n.ask(download_of(kRam, 100))[0], 0x74);
    Bytes img = image(100);
    img[50] ^= 0x01;
    send(n, img);
    EXPECT_EQ(n.ask(kStart), nrc(0x31, 0x24)) << "no 37 yet";
    ASSERT_EQ(n.ask({0x37}), (Bytes{0x77}));
    EXPECT_EQ(n.ask(kStart), nrc(0x31, 0x22)) << "a byte changed";
    EXPECT_FALSE(n.k.running);
}

TEST(SimKernelTest, TheFaultsBreakTheStartOrSilenceTheHelper)
{
    Loader n;
    const auto loaded = [&]() {
        ecuio_sim_kernel_end(n.k);
        ASSERT_EQ(n.ask(download_of(kRam, 100))[0], 0x74);
        send(n, image(100));
        ASSERT_EQ(n.ask({0x37}), (Bytes{0x77}));
    };
    n.k.faults.storm = true;
    loaded();
    EXPECT_EQ(n.ask(kStart), nrc(0x31, 0x78));
    EXPECT_FALSE(n.k.running);
    n.k.faults.storm = false;
    n.k.faults.refuse = true;
    loaded();
    EXPECT_EQ(n.ask(kStart), nrc(0x31, 0x22));
    n.k.faults.refuse = false;
    n.k.faults.silent = true;
    loaded();
    EXPECT_EQ(n.ask(kStart), kStarted);
    EXPECT_EQ(n.ask(kStart), Bytes{}) << "nothing once it runs";
    EXPECT_EQ(n.ask({0x34}), Bytes{});
}

