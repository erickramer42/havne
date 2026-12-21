#include <gtest/gtest.h>

#include "bridge_support.h"

#include <string>

TEST(BridgeTest, TriageWordsTheMocksEngineAsHavneCliDoesWithoutItsVin)
{
    SessionBridge bridge;
    EXPECT_TRUE(bridge.triageText().isEmpty()) << "not connected";
    ASSERT_TRUE(
        connectNow(bridge, QStringLiteral("mock://demo")).isEmpty());
    const std::string want = "Module 0x7E8: answers its reads\n";
    std::string t;
    EXPECT_TRUE(spinUntil(
        [&]() {
            t = bridge.triageText().toStdString();
            return t.find(want) != std::string::npos;
        },
        20000))
        << t;
    EXPECT_EQ(t.find("VIN"), std::string::npos) << t;
    EXPECT_NE(t.find("codes: "), std::string::npos) << t;
    ASSERT_TRUE(disconnectAndWait(bridge));
}
