
#include "test_bridge_conditions_support.h"

namespace {
ConditionSetPtr twoTermSet()
{
    const QByteArray file =
        R"({"havne_conditions":1,"conditions":[)"
        R"({"key":"s","name":"S","when":{"all":[)"
        R"({"signal":["id:1001"],"unit":"RPM","above":1},)"
        R"({"signal":["id:3001"],"unit":"km/h","above":1}]},)"
        R"("alert":{"level":"warning","banner":true}}]})";
    QString words;
    ConditionSetPtr set = loadConditionSet(file, &words);
    EXPECT_NE(set, nullptr) << words.toStdString();
    return set;
}

qint64 staleSince(const ConditionModel& model)
{
    return model.data(model.index(0), ConditionModel::StaleSinceMsRole)
        .toLongLong();
}
}

TEST(BridgeTest, TheConditionModelJudgesEachRowOfTheSetItHolds)
{
    {
        {
            const QByteArray many =
                R"({"havne_conditions":1,"conditions":[)"
                R"({"key":"a","name":"A","when":{"signal":["id:1001"],"unit":"RPM","above":1},)"
                R"("alert":{"level":"danger"}},)"
                R"({"key":"b","name":"B","when":{"signal":["id:3001"],"unit":"km/h","above":1},)"
                R"("alert":{"level":"warning"}},)"
                R"({"key":"c","name":"C","when":{"signal":["id:4001"],"unit":"%","above":1},)"
                R"("alert":{"level":"warning"}}]})";
            QString words;
            ConditionSetPtr first = loadConditionSet(many, &words);
            ConditionSetPtr second = loadConditionSet(many, &words);
            ASSERT_NE(first, nullptr) << words.toStdString();
            ASSERT_NE(second, nullptr) << words.toStdString();
            const ecuio_signal_set_t* mock = nullptr;
            ASSERT_EQ(ecuio_profile_lookup("mock", &mock), ECUIO_OK);
            ConditionModel model;
            model.setConditions(first.get(), mock, nullptr);
            int emits = 0;
            QObject::connect(
                &model, &QAbstractItemModel::dataChanged, &model, [&] {
                    if (++emits == 1) {
                        model.setConditions(second.get(), mock, nullptr);
                    }
                });
            ecuio_condition_state_t states[3] = {};
            for (ecuio_condition_state_t& s : states) {
                s.state = ECUIO_CONDITION_ON;
            }
            model.applyStates(states, 3);
            EXPECT_EQ(emits, 1);
            ASSERT_EQ(model.count(), 3);
            for (int i = 0; i < 3; ++i) {
                EXPECT_FALSE(
                    model.data(model.index(i), ConditionModel::LiveRole)
                        .toBool())
                    << "row " << i << " of the new set holds no old state";
            }
        }
        {
            ConditionSetPtr set = twoTermSet();
            ASSERT_NE(set, nullptr);
            const ecuio_signal_set_t* mock = nullptr;
            ASSERT_EQ(ecuio_profile_lookup("mock", &mock), ECUIO_OK);
            ConditionModel model;
            model.setConditions(set.get(), mock, nullptr);
            const auto since = [&model]() { return staleSince(model); };
            int notified = 0;
            QObject::connect(
                &model, &QAbstractItemModel::dataChanged,
                [&](const QModelIndex&, const QModelIndex&,
                    const QList<int>& roles) {
                    if (roles.contains(ConditionModel::StaleSinceMsRole)) {
                        ++notified;
                    }
                });
            std::map<uint32_t, qint64> readAt{{ECUIO_MOCK_SIG_RPM_ID, 200},
                                              {ECUIO_MOCK_SIG_SPEED_ID, 500}};
            int calls = 0;
            const auto read = [&](uint32_t id) {
                ++calls;
                return readAt[id];
            };
            constexpr qint64 offset = 1000000;
            ecuio_condition_state_t s{};
            s.state = ECUIO_CONDITION_ON;
            s.flags = ECUIO_CONDITION_STALE;
            model.applyStates(&s, 1);
            model.applyTerm(0, 1);
            EXPECT_EQ(notified, 0) << "the states leave the time to the judge";
            model.judgeStaleSince(read, offset);
            EXPECT_EQ(since(), offset + 500)
                << "the speed it went stale on, though the RPM read longer ago";
            EXPECT_EQ(notified, 1);
            calls = 0;
            model.judgeStaleSince(read, offset + 5);
            EXPECT_EQ(calls, 1) << "only the judged def is asked again";
            EXPECT_EQ(since(), offset + 500)
                << "taken once while it reads nothing";
            EXPECT_EQ(notified, 1) << "nothing moved, nothing notified";

            s.flags = 0;
            model.applyStates(&s, 1);
            model.judgeStaleSince(read, offset);
            EXPECT_EQ(since(), -1) << "fresh again";
            EXPECT_EQ(notified, 2);
            const auto idsFull = [&model]() {
                return model.data(model.index(0), ConditionModel::IdsFullRole)
                    .toBool();
            };
            EXPECT_FALSE(idsFull()) << "a table with room";
            bool idsFullNotified = false;
            QObject::connect(
                &model, &QAbstractItemModel::dataChanged,
                [&](const QModelIndex&, const QModelIndex&,
                    const QList<int>& roles) {
                    idsFullNotified =
                        idsFullNotified ||
                        roles.contains(ConditionModel::IdsFullRole);
                });
            s.flags = ECUIO_CONDITION_IDS_FULL;
            model.applyStates(&s, 1);
            EXPECT_TRUE(idsFull()) << "core's flag, as its state gives it";
            EXPECT_TRUE(idsFullNotified);
            s.flags = 0;
            model.applyStates(&s, 1);
            EXPECT_FALSE(idsFull()) << "room again";
            readAt[ECUIO_MOCK_SIG_SPEED_ID] = 900;
            s.flags = ECUIO_CONDITION_STALE;
            model.applyStates(&s, 1);
            model.judgeStaleSince(read, offset);
            EXPECT_EQ(since(), offset + 900)
                << "a new stretch, its stale term's time";

            model.setConditions(set.get(), mock, nullptr);
            model.applyTerm(0, 1);
            EXPECT_EQ(since(), -1) << "unjudged";
            readAt[ECUIO_MOCK_SIG_SPEED_ID] = -1;
            model.applyStates(&s, 1);
            const int unjudged = notified;
            model.judgeStaleSince(read, offset);
            EXPECT_EQ(since(), -1)
                << "its stale term has no value: no time to name";
            EXPECT_EQ(notified, unjudged) << "-1 still: nothing notified";
            readAt[ECUIO_MOCK_SIG_SPEED_ID] = 950;
            model.judgeStaleSince(read, offset);
            EXPECT_EQ(since(), offset + 200)
                << "it read since: the input read longest ago";
        }
        {
            ConditionSetPtr set = twoTermSet();
            ASSERT_NE(set, nullptr);
            const ecuio_signal_set_t* mock = nullptr;
            ASSERT_EQ(ecuio_profile_lookup("mock", &mock), ECUIO_OK);
            ConditionModel model;
            model.setConditions(set.get(), mock, nullptr);
            const auto since = [&model]() { return staleSince(model); };
            std::map<uint32_t, qint64> readAt{{ECUIO_MOCK_SIG_RPM_ID, 1000},
                                              {ECUIO_MOCK_SIG_SPEED_ID, 4000}};
            const auto read = [&](uint32_t id) { return readAt[id]; };
            ecuio_condition_state_t s{};
            s.state = ECUIO_CONDITION_OFF;
            s.flags = ECUIO_CONDITION_STALE;
            model.applyStates(&s, 1);
            model.judgeStaleSince(read, 0);
            EXPECT_EQ(since(), 1000) << "the RPM went quiet first";
            readAt[ECUIO_MOCK_SIG_RPM_ID] = 9000;
            model.judgeStaleSince(read, 0);
            EXPECT_EQ(since(), 4000)
                << "the RPM is back; the speed is still quiet";
            readAt[ECUIO_MOCK_SIG_RPM_ID] = 9100;
            model.judgeStaleSince(read, 0);
            EXPECT_EQ(since(), 4000) << "the RPM reading on moves nothing";
        }
    }
    {
        {
            SettingsDirScope settings;
            ScratchDir dir;
            QByteArray text = "host_us,timestamp_us,id,flags,data\n";
            for (int ms = 0; ms <= 4000; ms += 50) {
                const QByteArray t = QByteArray::number(qint64{ms} * 1000);
                text += t + ',' + t + ",0x7E8,0x0,41 0D 20\n";
                if (ms < 1000 || ms >= 3000) {
                    text += t + ',' + t + ",0x7E8,0x0,41 0C 0F A0\n";
                }
            }
            QFile f(dir.filePath(QStringLiteral("frames.csv")));
            ASSERT_TRUE(f.open(QIODevice::WriteOnly));
            ASSERT_EQ(f.write(text), text.size());
            f.close();

            SessionBridge bridge;
            const QString conditions =
                QStringLiteral(
                    R"({"havne_conditions":1,"conditions":[{"key":"rpm","name":"Running",)"
                    R"("when":{"all":[{"signal":["id:%1"],"unit":"km/h","above":-1},)"
                    R"({"signal":["id:%2"],"unit":"RPM","above":500,"max_age":0.5}]},)"
                    R"("alert":{"level":"warning","banner":true}}]})")
                    .arg(ECUIO_OBD2_SIG_SPEED_ID)
                    .arg(ECUIO_OBD2_SIG_RPM_ID);
            ASSERT_TRUE(isOk(bridge.saveConditions(conditions)));
            EXPECT_EQ(bridge.signalModel()->readAtMs(ECUIO_OBD2_SIG_RPM_ID), -1)
                << "no row before a session";
            const qint64 before = QDateTime::currentMSecsSinceEpoch();
            ASSERT_TRUE(
                connectNow(
                    bridge,
                    QStringLiteral("replay://%1?profile=obd2").arg(dir.path()))
                    .isEmpty());
            const ConditionModel* model = bridge.conditionModel();
            ASSERT_TRUE(rowReads(bridge, 0, "on"));
            EXPECT_EQ(
                conditionRow(model, 0).value(QStringLiteral("staleSinceMs")),
                QVariant(qint64{-1}))
                << "fresh";

            ASSERT_TRUE(spinUntil(
                [model]() {
                    return conditionRow(model, 0)
                        .value(QStringLiteral("stale"))
                        .toBool();
                },
                5000));
            const qint64 seen = QDateTime::currentMSecsSinceEpoch();
            const qint64 since = conditionRow(model, 0)
                                     .value(QStringLiteral("staleSinceMs"))
                                     .toLongLong();
            const qint64 rpmRead =
                bridge.signalModel()->readAtMs(ECUIO_OBD2_SIG_RPM_ID) +
                bridge.signalModel()->wallOffsetMs();
            EXPECT_LE(std::abs(since - rpmRead), 20)
                << "the RPM row's last value, not the speed's";
            EXPECT_GE(since, before + 800) << "the RPM ran for a second";
            EXPECT_LE(since, seen - 250)
                << "its age bound passed before it was stale";

            ASSERT_TRUE(spinUntil(
                [model]() {
                    return !conditionRow(model, 0)
                                .value(QStringLiteral("stale"))
                                .toBool();
                },
                5000));
            EXPECT_EQ(
                conditionRow(model, 0).value(QStringLiteral("staleSinceMs")),
                QVariant(qint64{-1}))
                << "fresh again once the RPM is back";
            ASSERT_TRUE(disconnectAndWait(bridge));
        }
        {
            SettingsDirScope dir;
            SessionBridge bridge;
            ASSERT_TRUE(isOk(bridge.saveConditions(QStringLiteral(
                R"({"havne_conditions":1,"conditions":[)"
                R"({"key":"fuel","name":"Fuel pressure",)"
                R"("when":{"signal":["obd2.pid_0a"],"unit":"kPa","above":1}},)"
                R"({"key":"unit","name":"Engine speed in Hz",)"
                R"("when":{"signal":["obd2.rpm"],"unit":"Hz","above":1}}]})"))));
            ASSERT_TRUE(connectNow(bridge, QStringLiteral(
                                               "mock://disclaims?profile=obd2"))
                            .isEmpty());
            const ConditionModel* model = bridge.conditionModel();
            ASSERT_TRUE(spinUntil(
                [&]() {
                    return conditionRow(model, 0)
                        .value(QStringLiteral("unavailable"))
                        .toBool();
                },
                5000));
            QVariantMap row = conditionRow(model, 0);
            EXPECT_EQ(row.value(QStringLiteral("why")).toString(),
                      QStringLiteral("the ECU doesn't send its signal"));
            EXPECT_EQ(row.value(QStringLiteral("defIds")).toList(),
                      QVariantList{ECUIO_OBD2_PID_SIG_ID(0x0A, 0)});
            row = conditionRow(model, 1);
            EXPECT_TRUE(row.value(QStringLiteral("unavailable")).toBool());
            EXPECT_EQ(row.value(QStringLiteral("why")).toString(),
                      QStringLiteral("its unit isn't its signal's"));
            EXPECT_EQ(row.value(QStringLiteral("defIds")).toList(),
                      QVariantList{ECUIO_OBD2_SIG_RPM_ID})
                << "a term bound to a def it can't judge still names it";
            EXPECT_EQ(ConditionModel::whyText(ECUIO_CONDITION_WHY_NONE),
                      QString());
            ASSERT_TRUE(disconnectAndWait(bridge));
        }
    }
}
