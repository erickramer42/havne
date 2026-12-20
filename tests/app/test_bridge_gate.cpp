
#include <gtest/gtest.h>

#include <QByteArray>
#include <QString>
#include <QTemporaryDir>

#include "../core/plugin/plugin_conversation_support.h"
#include "bridge_support.h"
#include "operation/operationflow.h"
#include "wasm_sandbox.h"

TEST(BridgeTest, AConversationPluginImportedAndConnectedStartsNoRuntime)
{
    SettingsDirScope dir;
    QTemporaryDir from;
    const uint64_t allocations = ecuio_wasm::runtime_allocations();
    const size_t bytes = ecuio_wasm::runtime_bytes_in_use();
    const QByteArray text =
        QByteArray::fromStdString(conversation_test::Made{}.json());
    {
        const auto loaded = conversation_test::load_packed(text.toStdString());
        ASSERT_NE(loaded, nullptr) << ecuio_last_error_detail();
        EXPECT_GT(conversation_test::conversation_of(loaded.get()).budget, 0u);
    }
    {
        SessionBridge bridge;
        const QVariantMap r = bridge.importPlugin(
            writeScratch(from.path(), QStringLiteral("t.json"), text));
        ASSERT_TRUE(isOk(r))
            << r.value(QStringLiteral("words")).toString().toStdString();
        ASSERT_TRUE(
            connectNow(bridge,
                       QStringLiteral("mock://gate?profile=plugin.talker.base"))
                .isEmpty());
        EXPECT_TRUE(spinUntil([&bridge]() { return bridge.frameCount() > 0; },
                              5000))
            << "the session delivered";
        EXPECT_TRUE(disconnectAndWait(bridge));
        EXPECT_EQ(removeEveryPlugin(bridge), 1);
    }
    EXPECT_EQ(ecuio_wasm::runtime_allocations(), allocations)
        << "a module was instantiated";
    EXPECT_EQ(ecuio_wasm::runtime_bytes_in_use(), bytes);
}

TEST(BridgeTest, AVehicleSetRunsItsTalkingPluginAndAsksWhichOfTwo)
{
    SettingsDirScope dir;
    QTemporaryDir from;
    SessionBridge bridge;
    auto* operation = bridge.property("operation").value<OperationFlow*>();
    const QByteArray one =
        QByteArray::fromStdString(conversation_test::Made{}.json());
    QByteArray two = one;
    two.replace(R"("id": "talker", "name": "Talker")",
                R"("id": "other", "name": "Other")");
    ASSERT_TRUE(isOk(bridge.importPlugin(
        writeScratch(from.path(), QStringLiteral("one.json"), one))));
    const QStringList picks{QStringLiteral("obd2"),
                            QStringLiteral("plugin.talker.base")};
    const QVariantMap set = bridge.vehicleSet(picks, {});
    EXPECT_EQ(set.value(QStringLiteral("talker")).toString(),
              QStringLiteral("talker"));
    const QString uri = QStringLiteral("mock://gate?profile=") +
                        set.value(QStringLiteral("profile")).toString();
    ASSERT_TRUE(connectNow(bridge, uri).isEmpty());
    EXPECT_EQ(operation->plugin().value(QStringLiteral("name")).toString(),
              QStringLiteral("Talker"))
        << "the merged set runs the plugin's code";
    EXPECT_TRUE(disconnectAndWait(bridge));

    ASSERT_TRUE(isOk(bridge.importPlugin(
        writeScratch(from.path(), QStringLiteral("two.json"), two))));
    const QStringList both = picks + QStringList{"plugin.other.base"};
    const QVariantMap unchosen = bridge.vehicleSet(both, {});
    EXPECT_EQ(unchosen.value(QStringLiteral("talkers")).toList().size(), 2);
    EXPECT_TRUE(unchosen.value(QStringLiteral("talker")).toString().isEmpty());
    ASSERT_TRUE(connectNow(bridge,
                           QStringLiteral("mock://gate?profile=") +
                               unchosen.value(QStringLiteral("profile"))
                                   .toString())
                    .isEmpty());
    EXPECT_EQ(operation->plugin().value(QStringLiteral("choose")).toStringList(),
              (QStringList{QStringLiteral("Talker"), QStringLiteral("Other")}));
    EXPECT_TRUE(disconnectAndWait(bridge));
    EXPECT_EQ(bridge.vehicleSet(both, {}, {}, QStringLiteral("other"))
                  .value(QStringLiteral("talker"))
                  .toString(),
              QStringLiteral("other"));
    EXPECT_EQ(removeEveryPlugin(bridge), 2);
}
