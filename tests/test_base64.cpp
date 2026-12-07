
#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "base64.h" /* core/src */

#include "plugin_conversation_support.h"

using conversation_test::base64;
using wasm_builder::bytes;

TEST(Base64Test, EveryLengthAndByteComesBackAsItWas)
{
    for (size_t n = 0; n <= 259; ++n) {
        bytes in(n);
        for (size_t i = 0; i < n; ++i) {
            in[i] = static_cast<uint8_t>(i * 7 + n);
        }
        const std::string text = base64(in);
        std::vector<uint8_t> out;
        ASSERT_TRUE(ecuio_base64_decode(text.data(), text.size(), &out)) << n;
        EXPECT_EQ(out, in) << n;
    }
    const std::string alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t d = 0; d < alphabet.size(); ++d) {
        EXPECT_EQ(ecuio_base64_value(alphabet[d]), static_cast<int>(d));
    }
    int taken = 0;
    for (int c = 0; c < 256; ++c) {
        taken += ecuio_base64_value(static_cast<char>(c)) >= 0 ? 1 : 0;
    }
    EXPECT_EQ(taken, 64) << "and no other character";
}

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
}
