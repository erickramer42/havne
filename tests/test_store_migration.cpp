// File/layer: tests/test_store_migration.cpp | GTest + QtCore, app-layer tests
// Testing: BRIDGE: BridgeTest (test_bridge)
//
// The move of the vehicles' signal files into the plugin store (ADR-0064
// Q6, app/storemigration.{h,cpp}). Each case stages a settings folder as
// an older Havne leaves it: a scratch ini with the vehicle book and the
// saved addresses, the copies in signals/, a third-party package in
// plugins/. A start is StoreMigration::run with a plugin store of its
// own, so two starts are two launches of the app.
//
// tests/data/vehiclebook holds the book in both formats, <case>.json the
// text an older Havne stored and <case>.expect.json the text the move
// writes for it, with the signal files they name in signals/. The move
// must write the second exactly; VehicleBook.qml must read each second.

#include "test_store_migration_support.h"

/* The contract with the page's reader: each book of the corpus becomes
 * exactly its format 2 text */
TEST(BridgeTest, OneStoreMigrationWritesEachCorpusBookAsItsFormat2)
{
    const QDir dir(corpus(QString()));
    QStringList cases;
    for (const QString& name :
         dir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        if (!name.endsWith(QStringLiteral(".expect.json"))) {
            cases << name.chopped(5);
        }
    }
    ASSERT_GE(cases.size(), 6);
    for (const QString& name : cases) {
        OldState old;
        ASSERT_TRUE(old.valid());
        const QString text = corpusText(name + QStringLiteral(".json"));
        keepCorpusSignals(old, text);
        old.set(kOldBook, text);
        const Report r = old.start();
        EXPECT_TRUE(r.marked) << name.toStdString();
        const QString expect =
            corpusText(name + QStringLiteral(".expect.json"));
        ASSERT_FALSE(expect.isEmpty()) << name.toStdString();
        EXPECT_EQ(old.text(kBook).toStdString(), expect.toStdString())
            << name.toStdString();
    }
}

/* A kill after any file or step, then a start: the folder and the
 * preferences end as one whole run leaves them */
TEST(BridgeTest, OneStoreMigrationStoppedAfterEachStepEndsTheSame)
{
    QMap<QString, QString> whole;
    QString wholeBook;
    {
        OldState old;
        ASSERT_TRUE(old.valid());
        stageWithUnmigrated(old);
        const Report r = old.start();
        ASSERT_TRUE(r.marked) << said(r);
        ASSERT_FALSE(r.stopped);
        whole = filesUnder(old.path());
        wholeBook = old.text(kBook);
        ASSERT_TRUE(whole.contains(QStringLiteral("plugins/unmigrated/") +
                                   sha256Of("as it was kept") +
                                   QStringLiteral(".json")))
            << said(whole);
    }

    struct Stop {
        Step step;
        int file;
        bool bookThere;
    };
    // Five files: three that move and two that don't
    const Stop stops[] = {{Step::File, 1, false},    {Step::File, 2, false},
                          {Step::File, 3, false},    {Step::File, 4, false},
                          {Step::File, 5, false},    {Step::Wrapped, 0, false},
                          {Step::Copied, 0, false},  {Step::Book, 0, true},
                          {Step::Addresses, 0, true}};
    for (const Stop& stop : stops) {
        const std::string at = "stopped after step " +
                               std::to_string(static_cast<int>(stop.step)) +
                               ", file " + std::to_string(stop.file);
        OldState old;
        ASSERT_TRUE(old.valid());
        stageWithUnmigrated(old);
        const QString uriBefore = old.text(kUri);
        StoreMigration::stopAfterForTesting(stop.step, stop.file);
        const Report first = old.start();
        EXPECT_TRUE(first.stopped) << at;
        EXPECT_FALSE(first.marked) << at;
        EXPECT_FALSE(marked()) << at;
        EXPECT_EQ(!old.text(kBook).isEmpty(), stop.bookThere) << at;
        EXPECT_EQ(QDir(StoreMigration::unmigratedRoot()).exists(),
                  stop.step != Step::File && stop.step != Step::Wrapped)
            << at << ": the bytes are kept only once every file is wrapped";
        EXPECT_EQ(old.text(kUri) != uriBefore, stop.step == Step::Addresses)
            << at << ": the addresses change only after the book is written";

        const Report second = old.start();
        EXPECT_FALSE(second.stopped) << at;
        EXPECT_TRUE(second.marked) << at << "\n" << said(second);
        EXPECT_EQ(second.made + second.kept, stop.bookThere ? 0 : 3) << at;
        EXPECT_EQ(old.text(kBook).toStdString(), wholeBook.toStdString()) << at;
        const QMap<QString, QString> now = filesUnder(old.path());
        EXPECT_EQ(now, whole) << at << "\n"
                              << said(now) << "\nwhole:\n"
                              << said(whole);
    }
}

/* A book under the new key is never written over, and its presence
 * alone keeps the files from being moved */
TEST(BridgeTest, OneStoreMigrationNeverWritesOverABookThatIsThere)
{
    OldState old;
    ASSERT_TRUE(old.valid());
    keepCorpusSignals(old);
    old.set(kOldBook, corpusText(QStringLiteral("two-vehicles.json")));
    const QString planted = QStringLiteral(
        "{\"format\":2,\"list\":[],\"picked\":\"\",\"salt\":\"mine\"}");
    old.set(kBook, planted);

    const Report r = old.start();
    EXPECT_TRUE(r.marked);
    EXPECT_EQ(r.made + r.kept + r.unmigrated, 0);
    EXPECT_EQ(old.text(kBook).toStdString(), planted.toStdString());
    EXPECT_TRUE(copies().isEmpty()) << "no file was wrapped";
    EXPECT_FALSE(QDir(StoreMigration::unmigratedRoot()).exists());

    // A value there that isn't text counts as a book too
    OldState other;
    ASSERT_TRUE(other.valid());
    keepCorpusSignals(other);
    other.set(kOldBook, corpusText(QStringLiteral("two-vehicles.json")));
    other.set(kBook, QStringList{QStringLiteral("a"), QStringLiteral("b")});
    EXPECT_TRUE(other.start().marked);
    EXPECT_TRUE(copies().isEmpty());
}

/* The page's Save and Remove of a file that didn't move, through the
 * bridge: the bytes the move kept, else the earlier folder's copy as it
 * is, written where the user chose; Remove takes the kept bytes alone.
 * The log names the file by its hash's start, never a path */
TEST(BridgeTest, OneStoreMigrationAFileThatDidntMoveIsSavedAndRemoved)
{
    const auto told = [](const QVariantMap& r) {
        return r.value(QStringLiteral("words")).toString();
    };
    const auto ok = [](const QVariantMap& r) {
        return r.value(QStringLiteral("ok")).toBool();
    };
    QTemporaryDir out;
    ASSERT_TRUE(out.isValid());
    const auto target = [&](const char* name) {
        return out.path() + QLatin1Char('/') + QString::fromLatin1(name);
    };
    const QString gone = sha256Of("never kept");
    const QString changed = sha256Of("as it was kept");
    {
        OldState old;
        ASSERT_TRUE(old.valid());
        writeBytes(old.copyOf(changed), "changed since");
        old.set(kOldBook,
                bookOf({vehicle(QStringLiteral("v1"), QString(),
                                {named(gone, QStringLiteral("Gone"),
                                       QStringLiteral("user.gone")),
                                 named(changed, QStringLiteral("Changed"),
                                       QStringLiteral("user.changed"))})}));
        SessionBridge bridge;
        QStringList log;
        QObject::connect(&bridge, &SessionBridge::logMessage, &bridge,
                         [&log](const QString& line) { log << line; });
        {
            QSettings prefs(old.prefsPath(), QSettings::IniFormat);
            (void)bridge.migrateStores(prefs);
        }
        ASSERT_EQ(StoreMigration::unmigrated(), QStringList{changed});
        // The kept bytes win over the earlier folder's copy
        writeBytes(old.copyOf(changed), "changed again");
        log.clear();

        QVariantMap r = bridge.saveUnmigratedFile(
            changed, QUrl::fromLocalFile(target("changed.json")));
        EXPECT_TRUE(ok(r)) << told(r).toStdString();
        EXPECT_EQ(told(r), QString());
        EXPECT_EQ(readBytes(target("changed.json")),
                  QByteArray("changed since"));
        ASSERT_EQ(log.size(), 1);
        EXPECT_EQ(log.constFirst(),
                  QStringLiteral("Signal file %1 that wasn't moved saved to "
                                 "a file (13 bytes)")
                      .arg(changed.left(12)));

        r = bridge.saveUnmigratedFile(gone,
                                      QUrl::fromLocalFile(target("gone.json")));
        EXPECT_FALSE(ok(r));
        EXPECT_EQ(told(r), QStringLiteral("Its copy is gone from the earlier "
                                          "version's folder"));
        EXPECT_FALSE(QFile::exists(target("gone.json")));
        ASSERT_EQ(log.size(), 2);
        EXPECT_EQ(log.constLast(),
                  QStringLiteral("Signal file %1 that wasn't moved not "
                                 "saved: %2")
                      .arg(gone.left(12), told(r)));
        for (const QString& line : std::as_const(log)) {
            EXPECT_FALSE(line.contains(out.path())) << line.toStdString();
            EXPECT_FALSE(line.contains(QStringLiteral("signals")))
                << line.toStdString();
        }

        r = bridge.saveUnmigratedFile(
            QStringLiteral("../store"),
            QUrl::fromLocalFile(target("escape.json")));
        EXPECT_FALSE(ok(r)) << "only a hash names a file";
        EXPECT_FALSE(QFile::exists(target("escape.json")));

        r = bridge.saveUnmigratedFile(
            changed, QUrl::fromLocalFile(out.path() +
                                         QStringLiteral("/none/such.json")));
        EXPECT_FALSE(ok(r));
        EXPECT_EQ(told(r), QStringLiteral("Couldn't write the file"));

        EXPECT_FALSE(bridge.removeUnmigratedFile(QStringLiteral("../store")));
        EXPECT_TRUE(bridge.removeUnmigratedFile(changed));
        EXPECT_TRUE(StoreMigration::unmigrated().isEmpty());
        EXPECT_EQ(readBytes(old.copyOf(changed)), QByteArray("changed again"))
            << "the earlier folder's copy is never removed";
    }

    // Bytes the move couldn't keep (kept false): the earlier folder's copy
    OldState blocked;
    ASSERT_TRUE(blocked.valid());
    const QString big = sha256Of("big");
    writeBytes(blocked.copyOf(changed), "changed since");
    writeBytes(blocked.copyOf(big), "x");
    ASSERT_TRUE(QFile::resize(blocked.copyOf(big),
                              StoreMigration::OldCopyMaxBytes + 1));
    writeBytes(StoreMigration::unmigratedRoot(), "in the way");
    blocked.set(kOldBook,
                bookOf({vehicle(QStringLiteral("v1"), QString(),
                                {named(changed, QStringLiteral("Changed"),
                                       QStringLiteral("user.changed")),
                                 named(big, QStringLiteral("Big"),
                                       QStringLiteral("user.big"))})}));
    SessionBridge bridge;
    {
        QSettings prefs(blocked.prefsPath(), QSettings::IniFormat);
        (void)bridge.migrateStores(prefs);
    }
    ASSERT_EQ(blocked.entry(0)
                  .value(QStringLiteral("unmigrated"))
                  .toArray()
                  .at(0)
                  .toObject()
                  .value(QStringLiteral("kept")),
              QJsonValue(false));
    QVariantMap r = bridge.saveUnmigratedFile(
        changed, QUrl::fromLocalFile(target("unkept.json")));
    EXPECT_TRUE(ok(r)) << told(r).toStdString();
    EXPECT_EQ(readBytes(target("unkept.json")), QByteArray("changed since"));
    r = bridge.saveUnmigratedFile(big, QUrl::fromLocalFile(target("big.json")));
    EXPECT_FALSE(ok(r));
    EXPECT_EQ(told(r), QStringLiteral("Its copy is over 64 MiB"));
    EXPECT_FALSE(QFile::exists(target("big.json")));
    ASSERT_TRUE(
        QFile::resize(blocked.copyOf(big), StoreMigration::OldCopyMaxBytes));
    r = bridge.saveUnmigratedFile(big, QUrl::fromLocalFile(target("big.json")));
    EXPECT_TRUE(ok(r)) << "a copy at the bound is saved";
    EXPECT_EQ(QFileInfo(target("big.json")).size(),
              StoreMigration::OldCopyMaxBytes);
    EXPECT_TRUE(bridge.removeUnmigratedFile(changed)) << "none kept to remove";
    EXPECT_TRUE(QFile::exists(blocked.copyOf(changed)));
}
