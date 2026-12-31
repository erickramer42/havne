
#include <gtest/gtest.h>

#include "formula_start.h"
#include "hex.h"

namespace {
TEST(TextHelpersTest, AFormulaStartsWithOneOfSixCharacters)
{
    for (const char* text : {"=1", "+1", "-1", "@a", "\tx", "\rx"}) {
        EXPECT_TRUE(ecuio_formula_start(text)) << text;
    }
    for (const char* text : {"", "a=", "1", " =1", "\nx", "x-", "\xEF\xBB\xBF=1"}) {
        EXPECT_FALSE(ecuio_formula_start(text)) << text;
    }
}

TEST(TextHelpersTest, ADigitReadsInItsBaseOnly)
{
    EXPECT_EQ(ecuio_hex::value_in('9', 10), 9);
    EXPECT_EQ(ecuio_hex::value_in('a', 10), -1);
    EXPECT_EQ(ecuio_hex::value_in('F', 16), 15);
    EXPECT_EQ(ecuio_hex::value_in('g', 16), -1);
}

TEST(TextHelpersTest, LowerHexTakesEveryCharacterIncludingTheFirst)
{
    EXPECT_TRUE(ecuio_hex::all_lower("09af", 4));
    EXPECT_TRUE(ecuio_hex::all_lower("", 0));
    EXPECT_FALSE(ecuio_hex::all_lower("0A", 2));
    EXPECT_FALSE(ecuio_hex::all_lower("A0", 2));
    EXPECT_FALSE(ecuio_hex::all_lower("0g0", 3));
    EXPECT_TRUE(ecuio_hex::all_lower("0Z", 1));
}
}
