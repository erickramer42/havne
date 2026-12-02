// File/layer: tests/test_bridge_conditions_tones.cpp | GTest + QtCore/Network, app-layer tests
// Testing: BRIDGE: BridgeTest (test_bridge)

#include "test_bridge_conditions_support.h"

TEST(BridgeTest, AFiringSoundsOnceInFiveSecondsAtTheLevelTheSetAttachedGives)
{
    {
        {
            ToneRun run;
            ASSERT_TRUE(run.start()) << run.log.join(u'\n').toStdString();
            EXPECT_EQ(run.danger(), 0u) << "nothing fired yet";

            ASSERT_TRUE(run.fire({0})) << run.log.join(u'\n').toStdString();
            EXPECT_EQ(run.danger(), 1u);
            EXPECT_EQ(run.warning(), 0u);

            ASSERT_TRUE(run.fire({0}));
            EXPECT_EQ(run.danger(), 1u) << "a second firing at once";
            // 3 s added leaves the ticks' own time 2 s of margin
            run.bridge.addToneTimeForTesting(3000000);
            ASSERT_TRUE(run.fire({0}));
            EXPECT_EQ(run.danger(), 1u) << "within 5 s of the tone";

            run.bridge.addToneTimeForTesting(2000000);
            ASSERT_TRUE(run.fire({0}));
            EXPECT_EQ(run.danger(), 2u) << "5 s after the tone";
            ASSERT_TRUE(disconnectAndWait(run.bridge));
        }
        {
            ToneRun run;
            ASSERT_TRUE(run.start()) << run.log.join(u'\n').toStdString();
            // A fourth condition that sounds, for the edit to turn off
            QByteArray four = toneConditions();
            four.replace(
                R"(]})",
                R"(,{"key":"off","name":"Off","when":{"signal":["id:1001"],)"
                R"("unit":"RPM","above":17000},)"
                R"("alert":{"level":"danger","sound":true}}]})");
            ASSERT_TRUE(run.bridge.saveConditions(QString::fromUtf8(four))
                            .value(QStringLiteral("ok"))
                            .toBool());
            ASSERT_EQ(run.bridge.conditionModel()->rowCount(), 4);
            const uint32_t before = run.bridge.conditionsGenerationForTesting();
            // Hot a warning, Warm without its sound, Quiet with one, and Off turned
            // off with its alert as it was
            const QByteArray edited(
                R"({"havne_conditions":1,"conditions":[)"
                R"({"key":"hot","name":"Hot","when":{"signal":["id:1001"],)"
                R"("unit":"RPM","above":20000},)"
                R"("alert":{"level":"warning","sound":true}},)"
                R"({"key":"warm","name":"Warm","when":{"signal":["id:1001"],)"
                R"("unit":"RPM","above":19000},)"
                R"("alert":{"level":"warning","banner":true}},)"
                R"({"key":"quiet","name":"Quiet","when":{"signal":["id:1001"],)"
                R"("unit":"RPM","above":18000},)"
                R"("alert":{"level":"danger","sound":true}},)"
                R"({"key":"off","name":"Off","enabled":false,)"
                R"("when":{"signal":["id:1001"],"unit":"RPM","above":17000},)"
                R"("alert":{"level":"danger","sound":true}}]})");
            ASSERT_TRUE(run.bridge.saveConditions(QString::fromUtf8(edited))
                            .value(QStringLiteral("ok"))
                            .toBool());
            ASSERT_EQ(run.bridge.conditionsGenerationForTesting(), before + 1);
            const auto late = [&run, before](uint32_t c, const char* line) {
                const ecuio_condition_event_t event =
                    conditionEvent(c, before, ECUIO_CONDITION_FIRED, 20001);
                run.bridge.dispatchConditionsForTesting(&event, 1);
                return spinUntil(
                    [&]() { return run.log.contains(QLatin1String(line)); },
                    5000);
            };

            ASSERT_TRUE(late(0, "Alert: Hot, 20001 RPM"))
                << run.log.join(u'\n').toStdString();
            EXPECT_EQ(run.warning(), 1u) << "the level the edit gave it";
            EXPECT_EQ(run.danger(), 0u) << "not the level it had";
            ASSERT_TRUE(late(1, "Alert: Warm, 20001 RPM"));
            EXPECT_EQ(run.warning(), 1u) << "its sound was turned off";
            ASSERT_TRUE(late(2, "Alert: Quiet, 20001 RPM"));
            EXPECT_EQ(run.danger(), 1u) << "its sound was turned on";
            ASSERT_TRUE(late(3, "Alert: Off, 20001 RPM"));
            EXPECT_EQ(run.danger(), 1u) << "the edit turned the condition off";
            EXPECT_EQ(run.warning(), 1u);
            ASSERT_TRUE(disconnectAndWait(run.bridge));
        }
    }
    {
        {
            auto fake = std::make_unique<FakeTones>();
            const std::shared_ptr<FakeTones::State> s = fake->s;
            s->failMakes = 1;
            AlertTone tone(std::move(fake), {50, 5000, 400});
            // Asks every 50 ms until the backend sees n makes
            const auto askUntilMade = [&](uint32_t level, int n) {
                for (int i = 0; i < 100; ++i) {
                    tone.play(level);
                    if (toneState(*s, 50, [n](FakeTones::State& t) {
                            return t.makes >= n;
                        })) {
                        return true;
                    }
                }
                return false;
            };
            ASSERT_TRUE(askUntilMade(ECUIO_ALERT_WARNING, 1));
            ASSERT_TRUE(askUntilMade(ECUIO_ALERT_WARNING, 2));
            ASSERT_TRUE(toneState(*s, 2000, [](FakeTones::State& t) {
                return t.starts.size() == 1;
            }));
            {
                std::lock_guard<std::mutex> lock(s->mutex);
                EXPECT_GE(s->makeTimes[1] - s->makeTimes[0],
                          std::chrono::milliseconds(400))
                    << "made again within the interval, though asked meanwhile";
                s->failStarts = 1;
            }

            // A start that fails releases the generator; a later ask makes another
            ASSERT_TRUE(askUntilMade(ECUIO_ALERT_DANGER, 3));
            ASSERT_TRUE(toneState(*s, 2000, [](FakeTones::State& t) {
                return t.starts.size() == 2;
            }));
            std::lock_guard<std::mutex> lock(s->mutex);
            ASSERT_EQ(s->releaseTimes.size(), 1u);
            EXPECT_GE(s->makeTimes[2] - s->releaseTimes[0],
                      std::chrono::milliseconds(400))
                << "made again within the interval after the failed start";
            EXPECT_EQ(s->starts[1].first, ECUIO_ALERT_DANGER);
        }
        {
            auto fake = std::make_unique<FakeTones>();
            const std::shared_ptr<FakeTones::State> s = fake->s;
            s->blockFirstMs = 700;
            AlertTone tone(std::move(fake), {50, 300, 5000});
            tone.play(ECUIO_ALERT_WARNING);
            ASSERT_TRUE(toneState(
                *s, 2000, [](FakeTones::State& t) { return t.makes == 1; }));
            tone.play(ECUIO_ALERT_DANGER); // waits behind the blocked start
            ASSERT_TRUE(spinUntil(
                [&tone]() { return tone.staleForTesting() == 1; }, 5000))
                << "the late danger wasn't dropped";
            {
                std::lock_guard<std::mutex> lock(s->mutex);
                ASSERT_EQ(s->starts.size(), 1u) << "the late danger played";
                EXPECT_EQ(s->starts[0].first, ECUIO_ALERT_WARNING);
            }
            tone.play(ECUIO_ALERT_DANGER);
            ASSERT_TRUE(toneState(*s, 2000, [](FakeTones::State& t) {
                return t.starts.size() == 2;
            }));
        }
    }
    {
        {
            SettingsDirScope dir;
            ASSERT_TRUE(dir.valid());
            SessionBridge bridge;
            QStringList log;
            QObject::connect(&bridge, &SessionBridge::logMessage,
                             [&log](const QString& line) { log << line; });
            ASSERT_TRUE(
                bridge.saveConditions(QString::fromUtf8(mockConditions()))
                    .value(QStringLiteral("ok"))
                    .toBool());
            ASSERT_TRUE(bridge.connectSession(QStringLiteral("mock://refused"))
                            .isEmpty());
            ASSERT_TRUE(rowReads(bridge, 0, "on"));
            ASSERT_TRUE(
                bridge.saveConditions(QString::fromUtf8(otherConditions()))
                    .value(QStringLiteral("ok"))
                    .toBool());
            ASSERT_EQ(bridge.conditionsGenerationForTesting(), 2u);
            // The mock's own firing of the second set first: one line, not a count
            ASSERT_TRUE(spinUntil(
                [&log]() {
                    return !linesStarting(log,
                                          QStringLiteral("Alert: Second set"))
                                .isEmpty();
                },
                5000));

            // The set before's firing, given while the attach is being refused
            const ecuio_condition_event_t during =
                conditionEvent(2, 1, ECUIO_CONDITION_FIRED, 6, 500000);
            bridge.failConditionsAttachesForTesting(1, [&bridge, &during]() {
                bridge.dispatchConditionsForTesting(&during, 1);
            });
            ASSERT_TRUE(
                bridge.saveConditions(QString::fromUtf8(toneConditions()))
                    .value(QStringLiteral("ok"))
                    .toBool());
            ASSERT_EQ(bridge.conditionsGenerationForTesting(), 2u) << "refused";
            const ecuio_condition_event_t events[] = {
                conditionEvent(2, 1, ECUIO_CONDITION_FIRED, 7, 1000000),
                conditionEvent(0, 2, ECUIO_CONDITION_FIRED, 8, 2000000, 1),
            };
            bridge.dispatchConditionsForTesting(events, 2);
            EXPECT_TRUE(spinUntil(
                [&log]() {
                    return log.contains(
                        QStringLiteral("Alert: Second set, 8 km/h"));
                },
                5000))
                << log.join(u'\n').toStdString();
            EXPECT_TRUE(
                log.contains(QStringLiteral("Condition: Moving fired 2 times")))
                << "the set before the one judged, during the refusal and "
                   "after: "
                << log.join(u'\n').toStdString();
            ASSERT_TRUE(disconnectAndWait(bridge));
        }
        {
            SettingsDirScope dir;
            ASSERT_TRUE(dir.valid());
            const QByteArray typo =
                R"({"havne_conditions":1,"conditions":[{"key":"x"}]})";
            {
                QFile file(ConditionStore::path());
                ASSERT_TRUE(QDir().mkpath(QFileInfo(file).absolutePath()));
                ASSERT_TRUE(file.open(QIODevice::WriteOnly));
                file.write(typo);
            }
            SessionBridge bridge;
            EXPECT_TRUE(bridge.conditionsProblem().startsWith(
                QStringLiteral("The saved conditions weren't read: ")))
                << bridge.conditionsProblem().toStdString();
            EXPECT_EQ(bridge.conditionsText(), QString::fromUtf8(typo));
            EXPECT_EQ(bridge.conditionModel()->rowCount(), 0);
            EXPECT_EQ(readFile(ConditionStore::path()), typo)
                << "the file left as it was";

            ASSERT_TRUE(
                bridge.saveConditions(QString::fromUtf8(mockConditions()))
                    .value(QStringLiteral("ok"))
                    .toBool());
            EXPECT_EQ(bridge.conditionsProblem(), QString());
            EXPECT_EQ(bridge.conditionsText(),
                      QString::fromUtf8(mockConditions()));
            EXPECT_EQ(readFile(ConditionStore::path()), mockConditions());
            EXPECT_EQ(bridge.conditionModel()->rowCount(), 3);
        }
    }
}
