// File/layer: tests/test_store_migration_marks.cpp | GTest + QtCore, app-layer tests
// Testing: BRIDGE: BridgeTest (test_bridge)

#include "test_store_migration_support.h"

TEST(BridgeTest,
     OneStoreMigrationRenamesAddressesAndLosesNothingOfAnUnreadableBook)
{
    {
        const QByteArray moved = signalFile(QStringLiteral("P"));
        const QString gone = sha256Of("never kept");
        struct Row {
            const char* was;
            const char* is;
        };
        const Row rows[] = {
            {"elm327://COM5?profile=user.p",
             "elm327://COM5?profile=plugin.p.base"},
            {"elm327://COM5?profile=user.p&did=F190",
             "elm327://COM5?did=F190&profile=plugin.p.base"},
            {"elm327://COM5?baud=38400&profile=obd2&profile=user.p&identify=0",
             "elm327://COM5?baud=38400&identify=0&profile=plugin.p.base"},
            {"elm327://COM5?profile=user.p&profile=obd2",
             "elm327://COM5?profile=user.p&profile=obd2"},
            {"elm327://COM5?profile=obd2", "elm327://COM5?profile=obd2"},
            {"elm327://COM5?profile=plugin.x.y",
             "elm327://COM5?profile=plugin.x.y"},
            {"elm327://COM5?profile=user.other",
             "elm327://COM5?profile=user.other"},
            {"elm327://COM5?profile=user.gone",
             "elm327://COM5?profile=user.gone"},
            {"elm327://COM5?myprofile=user.p",
             "elm327://COM5?myprofile=user.p"},
            {"mock://demo", "mock://demo"},
            {"elm327://COM5?profile=", "elm327://COM5?profile="},
            {"", ""},
        };
        const int changed = 3;

        OldState old;
        ASSERT_TRUE(old.valid());
        old.keep(moved);
        const QByteArray nameless =
            signalFile(QStringLiteral("Q"), QStringLiteral("D101"));
        old.keep(nameless);
        ASSERT_EQ(profileOf(listed(moved)), QStringLiteral("user.p"));
        QJsonArray vehicles;
        QJsonArray recent;
        int n = 0;
        for (const Row& row : rows) {
            const QJsonArray files =
                n == 0 ? QJsonArray{listed(moved),
                                    named(gone, QStringLiteral("Gone"),
                                          QStringLiteral("user.gone")),
                                    named(sha256Of(nameless),
                                          QStringLiteral("Q"), QString())}
                       : QJsonArray();
            vehicles.append(vehicle(QStringLiteral("v%1").arg(++n),
                                    QString::fromLatin1(row.was), files));
            recent.append(QString::fromLatin1(row.was));
        }
        old.set(kOldBook, bookOf(vehicles));
        old.set(kRecentUris, compact(recent));
        old.set(kUri, QString::fromLatin1(rows[1].was));

        const Report r = old.start();
        ASSERT_TRUE(r.marked) << said(r);
        EXPECT_EQ(r.addresses, changed + 1);
        EXPECT_EQ(old.text(kUri), QString::fromLatin1(rows[1].is));
        const QJsonArray now =
            QJsonDocument::fromJson(old.text(kRecentUris).toUtf8()).array();
        ASSERT_EQ(now.size(), n);
        for (int i = 0; i < n; ++i) {
            EXPECT_EQ(now.at(i).toString().toStdString(), rows[i].is)
                << "recent " << rows[i].was;
            EXPECT_EQ(old.entry(i)
                          .value(QStringLiteral("uri"))
                          .toString()
                          .toStdString(),
                      rows[i].is)
                << "vehicle " << rows[i].was;
        }

        // A recent list that isn't an array of text is left byte for byte,
        // and nothing else is given up for it
        for (const QString& damaged :
             {QStringLiteral("[\"elm327://COM5?profile=user.p\",5]"),
              QStringLiteral("{\"0\":\"elm327://COM5?profile=user.p\"}"),
              QStringLiteral("[\"elm327://COM5?profile=user.p\"")}) {
            OldState other;
            ASSERT_TRUE(other.valid());
            other.keep(moved);
            other.set(kOldBook, bookOf({vehicle(QStringLiteral("v1"), QString(),
                                                {listed(moved)})}));
            other.set(kRecentUris, damaged);
            other.set(kUri, QString::fromLatin1(rows[0].was));
            const Report d = other.start();
            EXPECT_TRUE(d.marked);
            EXPECT_EQ(d.addresses, 1);
            EXPECT_EQ(other.text(kRecentUris).toStdString(),
                      damaged.toStdString());
            EXPECT_EQ(other.text(kUri), QString::fromLatin1(rows[0].is));
        }
    }
    {
        const QByteArray one = signalFile(QStringLiteral("One"));
        const QByteArray two =
            signalFile(QStringLiteral("Two"), QStringLiteral("D101"));
        const QByteArray bad = "{\"havne_signals\":1,\"name\":";
        const QString address =
            QStringLiteral("elm327://COM5?profile=user.one");
        const QString renamed =
            QStringLiteral("elm327://COM5?profile=plugin.one.base");
        ASSERT_EQ(profileOf(listed(one)), QStringLiteral("user.one"));
        for (const QString& unreadable :
             {QStringLiteral("{\"salt\":\"s\",\"picked\":\"\",\"list\":5}"),
              QStringLiteral("{\"salt\":\"s\",\"list\":["),
              QStringLiteral("[]")}) {
            OldState old;
            ASSERT_TRUE(old.valid());
            old.keep(one);
            old.keep(two);
            const QString badSha = old.keep(bad);
            old.set(kOldBook, unreadable);
            old.set(kUri, address);
            old.set(kRecentUris,
                    compact({address, QStringLiteral("elm327://COM5?profile="
                                                     "user.three")}));
            const QMap<QString, QString> before = filesUnder(old.signalsRoot());

            const Report r = old.start();
            EXPECT_TRUE(r.marked) << said(r);
            EXPECT_EQ(r.made, 2);
            EXPECT_EQ(r.unmigrated, 0);
            EXPECT_EQ(r.unnamed, 1) << "the one that doesn't load";
            EXPECT_EQ(r.addresses, 2);
            EXPECT_EQ(old.text(kUri), renamed);
            EXPECT_EQ(old.text(kRecentUris),
                      compact({renamed, QStringLiteral("elm327://COM5?profile="
                                                       "user.three")}));
            EXPECT_TRUE(r.lines.contains(QStringLiteral(
                "The vehicle list couldn't be read: every stored signal file "
                "that loads is now a plugin of your own, picked by no "
                "vehicle")))
                << said(r);
            EXPECT_TRUE(r.lines.contains(
                QStringLiteral("Signal files left in the old folder: 1")))
                << said(r);
            EXPECT_FALSE(r.lines.contains(kNotKept)) << said(r);
            EXPECT_EQ(old.text(kOldBook).toStdString(),
                      unreadable.toStdString());
            const QJsonObject book = old.book();
            EXPECT_EQ(book.size(), 5) << old.text(kBook).toStdString();
            EXPECT_EQ(book.value(QStringLiteral("format")).toInt(), 2);
            EXPECT_EQ(book.value(QStringLiteral("list")),
                      QJsonValue(QJsonArray()));
            EXPECT_EQ(book.value(QStringLiteral("picked")),
                      QJsonValue(QString()));
            EXPECT_EQ(book.value(QStringLiteral("salt")),
                      QJsonValue(QString()));
            const QJsonArray loose =
                book.value(QStringLiteral("unmigrated")).toArray();
            ASSERT_EQ(loose.size(), 1);
            const QJsonObject left = loose.at(0).toObject();
            EXPECT_EQ(left.size(), 4);
            EXPECT_EQ(left.value(QStringLiteral("sha256")).toString(), badSha);
            EXPECT_EQ(left.value(QStringLiteral("name")),
                      QJsonValue(QString()));
            EXPECT_TRUE(left.value(QStringLiteral("words"))
                            .toString()
                            .startsWith(QStringLiteral("line 1, column ")));
            EXPECT_EQ(left.value(QStringLiteral("kept")), QJsonValue(false));
            EXPECT_EQ(filesUnder(old.signalsRoot()), before);
            EXPECT_FALSE(QDir(StoreMigration::unmigratedRoot()).exists())
                << "its bytes stay in the old folder";
            EXPECT_EQ(copies().size(), 2);
            for (const char* id : {"one", "two"}) {
                const QJsonObject facts = factsOf(QString::fromLatin1(id));
                EXPECT_TRUE(facts.value(QStringLiteral("mine")).toBool()) << id;
                EXPECT_FALSE(facts.contains(QStringLiteral("importedFor")))
                    << id;
            }
            EXPECT_TRUE(QFile::exists(old.copyOf(badSha)));
        }

        // A start that only finishes the addresses reads the copies again
        OldState old;
        ASSERT_TRUE(old.valid());
        old.keep(one);
        old.set(kOldBook, QStringLiteral("[]"));
        old.set(kUri, address);
        StoreMigration::stopAfterForTesting(Step::Book);
        ASSERT_TRUE(old.start().stopped);
        ASSERT_EQ(old.text(kUri), address);
        const Report r = old.start();
        EXPECT_TRUE(r.marked) << said(r);
        EXPECT_EQ(r.addresses, 1);
        EXPECT_EQ(old.text(kUri), renamed);
    }
}

TEST(BridgeTest, OneStoreMigrationSetsTheMarkOnlyOnceTheIndexAndBookAreWritten)
{
    {
        OldState old;
        ASSERT_TRUE(old.valid());
        const Report r = old.start();
        EXPECT_TRUE(r.ran);
        EXPECT_TRUE(r.marked);
        EXPECT_TRUE(r.lines.isEmpty()) << said(r);
        EXPECT_EQ(r.made + r.kept + r.unmigrated + r.unnamed + r.addresses, 0);
        EXPECT_EQ(old.text(kBook),
                  QStringLiteral("{\"format\":2,\"list\":[],\"picked\":\"\","
                                 "\"salt\":\"\"}"));
        EXPECT_FALSE(old.has(kOldBook));
        EXPECT_FALSE(old.has(kUri));
        EXPECT_FALSE(old.has(kRecentUris));
        EXPECT_EQ(filesUnder(PluginStore::root()).keys(),
                  QStringList{QStringLiteral("store.json")});
        EXPECT_FALSE(QDir(old.signalsRoot()).exists());
        EXPECT_FALSE(old.start().ran);

        // An empty book beside copies whose delete never finished
        OldState strays;
        ASSERT_TRUE(strays.valid());
        strays.keep(signalFile(QStringLiteral("Stray")));
        strays.keep(
            signalFile(QStringLiteral("Other"), QStringLiteral("D101")));
        const QByteArray kept = signalFile(QStringLiteral("Kept"));
        strays.keep(kept);
        writeBytes(strays.signalsRoot() + QStringLiteral("/abc123.json"), "{}");
        strays.set(kOldBook, bookOf({vehicle(QStringLiteral("v1"), QString(),
                                             {listed(kept)})}));
        const QMap<QString, QString> before = filesUnder(strays.signalsRoot());
        const Report s = strays.start();
        EXPECT_TRUE(s.marked);
        EXPECT_EQ(s.made, 1);
        EXPECT_EQ(s.unnamed, 2) << "a file not named by a hash is no copy";
        EXPECT_TRUE(s.lines.contains(
            QStringLiteral("Signal files left in the old folder: 2")))
            << said(s);
        EXPECT_TRUE(s.lines.filter(kNotKept.chopped(1)).isEmpty())
            << "no keep was tried: " << said(s);
        EXPECT_EQ(copies().size(), 1) << "only the file a vehicle names moved";
        EXPECT_EQ(filesUnder(strays.signalsRoot()), before);
        /* Each copy no vehicle names has a record of the book's own, kept
         * false: its bytes are only in the old folder */
        const QJsonArray own =
            strays.book().value(QStringLiteral("unmigrated")).toArray();
        ASSERT_EQ(own.size(), 2) << strays.text(kBook).toStdString();
        for (const auto& v : own) {
            EXPECT_EQ(v.toObject().value(QStringLiteral("kept")),
                      QJsonValue(false));
            EXPECT_EQ(v.toObject().value(QStringLiteral("words")).toString(),
                      QStringLiteral("No vehicle lists it"));
        }
    }
    {
        OldState old;
        ASSERT_TRUE(old.valid());
        const QByteArray file = signalFile(QStringLiteral("One"));
        old.keep(file);
        old.set(kOldBook, bookOf({vehicle(QStringLiteral("v1"), QString(),
                                          {listed(file)})}));
        const QByteArray later = "{\"format\":2,\"plugins\":{}}";
        writeBytes(indexPath(), later);

        const Report r = old.start();
        EXPECT_TRUE(r.ran);
        EXPECT_FALSE(r.marked);
        EXPECT_FALSE(r.stopped);
        EXPECT_EQ(r.made, 1);
        EXPECT_EQ(r.lines.count(kIndexStuck), 1) << said(r);
        EXPECT_EQ(old.picks(0), QStringList{QStringLiteral("plugin.one.base")});
        EXPECT_EQ(readBytes(indexPath()), later);
        const QString book = old.text(kBook);
        const QMap<QString, QString> after = filesUnder(old.path());
        ASSERT_EQ(copies().size(), 1);

        const Report again = old.start();
        EXPECT_TRUE(again.ran);
        EXPECT_FALSE(again.marked);
        EXPECT_EQ(again.made + again.kept, 0);
        EXPECT_EQ(again.lines, QStringList{kIndexStuck}) << said(again);
        EXPECT_EQ(old.text(kBook).toStdString(), book.toStdString());
        EXPECT_EQ(filesUnder(old.path()), after);
    }
    {
        OldState old;
        ASSERT_TRUE(old.valid());
        const QByteArray file = signalFile(QStringLiteral("One"));
        old.keep(file);
        old.set(kOldBook, bookOf({vehicle(QStringLiteral("v1"), QString(),
                                          {listed(file)})}));
        const QFile::Permissions before = QFile::permissions(old.prefsPath());
        ASSERT_TRUE(QFile::setPermissions(old.prefsPath(),
                                          QFile::ReadOwner | QFile::ReadUser));
        if (QFileInfo(old.prefsPath()).isWritable()) {
            QFile::setPermissions(old.prefsPath(), before);
            GTEST_SKIP() << "this account writes a read-only file";
        }

        const Report r = old.start();
        EXPECT_FALSE(r.marked);
        EXPECT_FALSE(r.stopped);
        EXPECT_FALSE(marked());
        EXPECT_EQ(r.made, 1);
        EXPECT_TRUE(r.lines.contains(QStringLiteral(
            "The vehicle list couldn't be saved: the move runs again at the "
            "next start")))
            << said(r);
        ASSERT_TRUE(QFile::setPermissions(old.prefsPath(), before));

        const Report again = old.start();
        EXPECT_TRUE(again.marked) << said(again);
        EXPECT_EQ(again.made, 0);
        EXPECT_EQ(old.picks(0), QStringList{QStringLiteral("plugin.one.base")});
        EXPECT_EQ(copies().size(), 1);
    }
}

TEST(BridgeTest,
     OneStoreMigrationCarriesTheBookAsFormedAndRetriesUnwrittenAddresses)
{
    {
        OldState old;
        ASSERT_TRUE(old.valid());
        const QByteArray own = signalFile(QStringLiteral("Second own"));
        const QString sha = old.keep(own);
        const QJsonArray files{listed(own)};
        old.set(kOldBook,
                bookOf({vehicle(QStringLiteral("v1"), QString(), files),
                        vehicle(QStringLiteral("v2"), QString(), files, sha),
                        vehicle(QStringLiteral("v3"), QString(), files, sha)}));
        const Report r = old.start();
        ASSERT_TRUE(r.marked) << said(r);
        EXPECT_EQ(r.made, 1);
        EXPECT_EQ(r.kept, 0) << "wrapped once";
        EXPECT_EQ(factsOf(QStringLiteral("second-own"))
                      .value(QStringLiteral("importedFor"))
                      .toString(),
                  QStringLiteral("v2"));
        const QString profile = QStringLiteral("plugin.second-own.base");
        EXPECT_EQ(old.entry(0).value(QStringLiteral("own")).toString(),
                  QString());
        EXPECT_EQ(old.entry(1).value(QStringLiteral("own")).toString(),
                  profile);
        EXPECT_EQ(old.entry(2).value(QStringLiteral("own")).toString(), profile)
            << "a duplicated vehicle shares the file";
        for (int i = 0; i < 3; ++i) {
            EXPECT_EQ(old.picks(i), QStringList{profile}) << i;
        }
    }
    {
        OldState old;
        ASSERT_TRUE(old.valid());
        const QByteArray good = signalFile(QStringLiteral("Good"));
        old.keep(good);
        const QString gone = sha256Of("never kept");
        QJsonObject odd =
            vehicle(QStringLiteral("v1"), QString(),
                    {listed(good), listed(good), 7,
                     named(QStringLiteral("nope"), QStringLiteral("Nope"),
                           QStringLiteral("user.nope")),
                     named(gone.left(63), QStringLiteral("Short"),
                           QStringLiteral("user.short")),
                     named(gone, QString(), QStringLiteral("user.gone"))},
                    QString(), QStringLiteral("plugin.good.base"));
        odd.insert(QStringLiteral("uri"), 7);
        QJsonObject bare = vehicle(QStringLiteral("v2"), QString(), {});
        bare.remove(QStringLiteral("uri"));
        old.set(kOldBook, bookOf({5, odd, QStringLiteral("text"), bare}));

        const Report r = old.start();
        ASSERT_TRUE(r.marked) << said(r);
        EXPECT_EQ(r.made, 1);
        EXPECT_EQ(r.kept, 0);
        EXPECT_EQ(r.unmigrated, 1);
        EXPECT_TRUE(r.lines.contains(QStringLiteral("Signal file not moved: ") +
                                     gone.left(12) + QStringLiteral(": ") +
                                     kMissing))
            << said(r);
        const QJsonArray list =
            old.book().value(QStringLiteral("list")).toArray();
        ASSERT_EQ(list.size(), 2) << "the two vehicles";
        EXPECT_EQ(old.entry(0).value(QStringLiteral("id")).toString(),
                  QStringLiteral("v1"));
        EXPECT_EQ(old.picks(0),
                  QStringList{QStringLiteral("plugin.good.base")});
        EXPECT_EQ(old.entry(0).value(QStringLiteral("uri")),
                  QJsonValue(QString()));
        EXPECT_EQ(old.entry(1).value(QStringLiteral("uri")),
                  QJsonValue(QString()))
            << "an entry with no address has an empty one";
        const QJsonArray unmigrated =
            old.entry(0).value(QStringLiteral("unmigrated")).toArray();
        ASSERT_EQ(unmigrated.size(), 1) << "only what names a copy by its hash";
        EXPECT_EQ(unmigrated.at(0).toObject().value(QStringLiteral("sha256")),
                  gone);
        EXPECT_FALSE(old.book().contains(QStringLiteral("unmigrated")))
            << "the book's own list is for a book that couldn't be read";
    }
    {
        OldState old;
        ASSERT_TRUE(old.valid());
        stageTwoVehicles(old);
        StoreMigration::stopAfterForTesting(Step::Book);
        ASSERT_TRUE(old.start().stopped);
        const QFile::Permissions before = QFile::permissions(old.prefsPath());
        ASSERT_TRUE(QFile::setPermissions(old.prefsPath(),
                                          QFile::ReadOwner | QFile::ReadUser));
        if (QFileInfo(old.prefsPath()).isWritable()) {
            QFile::setPermissions(old.prefsPath(), before);
            GTEST_SKIP() << "this account writes a read-only file";
        }

        const Report r = old.start();
        EXPECT_FALSE(r.marked);
        EXPECT_FALSE(r.stopped);
        EXPECT_FALSE(marked());
        EXPECT_EQ(r.addresses, 0);
        EXPECT_EQ(r.lines, QStringList{kAddressesStuck}) << said(r);
        ASSERT_TRUE(QFile::setPermissions(old.prefsPath(), before));

        const Report again = old.start();
        EXPECT_TRUE(again.marked) << said(again);
        EXPECT_EQ(
            old.text(kUri),
            QStringLiteral("elm327://COM5?profile=plugin.shared-pids.base"));
    }
}
