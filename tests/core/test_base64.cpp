
#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "base64.h"

#include "plugin/plugin_conversation_support.h"

using conversation_test::base64;
using wasm_builder::bytes;

TEST(Base64Test, OnlyTheOneTextOfSomeBytesDecodes)
{
    const char* const refused[] = {
        "Zg",   "Zg=",      "Zm9vY",    "Z===",     "====", "=g==",
        "Zg=v", "Zg==Zg==", "Zm8=Zm8=", "Zm9v\n",   "Zm 9", "Zm9-",
        "Zm9_", "Zh==",     "Zm9=",     "Zm9v\x80",
    };
    for (const char* text : refused) {
        std::vector<uint8_t> out;
        EXPECT_FALSE(ecuio_base64_decode(text, std::strlen(text), &out))
            << '"' << text << '"';
    }
    const char nul[] = {'Z', 'm', '\0', 'v'};
    std::vector<uint8_t> out;
    EXPECT_FALSE(ecuio_base64_decode(nul, sizeof nul, &out)) << "a NUL";
    size_t n = 0;
    EXPECT_FALSE(ecuio_base64_size("Zm9", 3, &n));
    EXPECT_TRUE(ecuio_base64_size("Zm9v", 4, &n));
    EXPECT_EQ(n, 3u);

    const char* const vectors[] = {"",         "Zg==",     "Zm8=",   "Zm9v",
                                   "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"};
    const char plain[] = "foobar";
    for (size_t len = 0; len < sizeof vectors / sizeof *vectors; ++len) {
        EXPECT_EQ(ecuio_base64_encode(
                      reinterpret_cast<const uint8_t*>(plain), len),
                  vectors[len])
            << len;
    }
    const uint8_t high[] = {0xFB, 0xFF, 0xBF, 0x00};
    EXPECT_EQ(ecuio_base64_encode(high, 4), "+/+/AA==");
}
