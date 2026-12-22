#include <gtest/gtest.h>

#include "bridge_support.h"

#include <string>

TEST(BridgeTest, TriageWordsTheMocksEngineAsHavneCliDoesWithoutItsVin)
{
    SessionBridge bridge;
    std::string t;
    int ready = 0;
    bool inflight = false;
    QObject::connect(&bridge, &SessionBridge::triageTextReady,
                     [&](const QString& text) {
                         t = text.toStdString();
                         ++ready;
                         inflight = false;
                     });
    bridge.requestTriage();
    EXPECT_EQ(ready, 1) << "not connected";
    EXPECT_TRUE(t.empty());
    ASSERT_TRUE(
        connectNow(bridge, QStringLiteral("mock://demo")).isEmpty());
    const std::string want = "Module 0x7E8: answers its reads\n";
    EXPECT_TRUE(spinUntil(
        [&]() {
            if (!inflight && t.find(want) == std::string::npos) {
                inflight = true;
                bridge.requestTriage();
            }
            return t.find(want) != std::string::npos;
        },
        20000))
        << t;
    EXPECT_EQ(t.find("VIN"), std::string::npos) << t;
    EXPECT_NE(t.find("codes: "), std::string::npos) << t;
    ASSERT_TRUE(disconnectAndWait(bridge));
}
