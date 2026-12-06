
#pragma once

#include <cmath>
#include <gtest/gtest.h>

#include <stdexcept>

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "sessionbridge.h"   // SessionBridge + FrameListModel
#include <ecuio/profile.h>
#include <ecuio/signals.h>
#include <ecuio/version.h>
#include <ecuio/serial.h>
#include <ecuio/signal_sets.h>
#include "ecuio/internal.h" // core's recorder seams (a failed write)
#include <ecuio/obdb.h> // ECUIO_OBDB_MAX_BYTES
#include "pid_support.h" // core/src: core's judgment, fed to the model

#include "test_paths.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "fake_control.h"   // the fake J2534 DLL's control page
#endif

inline std::vector<uint16_t> unsupportedIds(const ecuio_channel_support_t* reports,
                                     uint32_t n)
{
    const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
    std::vector<uint16_t> ids(set->count);
    ids.resize(ecuio_unsupported_signals(*set, reports, n, ids.data(),
                                         static_cast<uint32_t>(ids.size())));
    return ids;
}

inline void spinLoop(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

template <typename Predicate>
bool spinUntil(Predicate pred, int timeout_ms, int step_ms = 50)
{
    QElapsedTimer clock;
    clock.start();
    while (!pred()) {
        if (clock.elapsed() >= timeout_ms) {
            return false;
        }
        spinLoop(step_ms);
    }
    return true;
}

inline bool disconnectAndWait(SessionBridge& bridge, int timeout_ms = 5000)
{
    bridge.disconnectSession();
    return spinUntil([&bridge]() { return !bridge.disconnecting(); }, timeout_ms, 10);
}

inline bool isOk(const QVariantMap& answer)
{
    return answer.value(QStringLiteral("ok")).toBool();
}

struct ScratchDir : QTemporaryDir {
    ScratchDir()
    {
        if (!isValid()) {
            throw std::runtime_error("no scratch folder");
        }
    }
};

struct RootedBridge : SessionBridge {
    explicit RootedBridge(const QTemporaryDir& root)
    {
        setRecordingsRootForTesting(root.path());
    }
};

struct LogTap : QStringList {
    explicit LogTap(SessionBridge& bridge)
    {
        QObject::connect(&bridge, &SessionBridge::logMessage,
                         [this](const QString& line) { *this << line; });
    }
    LogTap(const LogTap&) = delete;
    LogTap& operator=(const LogTap&) = delete;
};

inline QByteArray readFile(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

inline QList<QByteArray> fileLines(const QString& path)
{
    QList<QByteArray> lines;
    for (QByteArray line : readFile(path).split('\n')) {
        if (line.endsWith('\r')) line.chop(1);
        if (!line.isEmpty()) lines << line;
    }
    return lines;
}

inline QStringList recordingFolders(const QString& root)
{
    return QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
}

struct EnvRestore {
    const char* name;
    bool had;
    QByteArray value;
    explicit EnvRestore(const char* n)
        : name(n), had(qEnvironmentVariableIsSet(n)), value(qgetenv(n)) {}
    ~EnvRestore() { had ? qputenv(name, value) : qunsetenv(name); }
    EnvRestore(const EnvRestore&) = delete;
    EnvRestore& operator=(const EnvRestore&) = delete;
};

inline const char* const kFakeEcuDiagnosticsLine =
    "ECU 0x7E8 diagnostics: MIL on; stored P0301 P0420 U0100; pending P0171 "
    "C0035 B1001; permanent P0420; readiness 8 of 8 complete; freeze frame "
    "for P0301";

inline void plotOnly(SignalListModel* model, const std::vector<uint16_t>& ids)
{
    QStringList plotted;
    QStringList unplotted;
    for (int r = 0; r < model->rowCount(); ++r) {
        const QModelIndex i = model->index(r);
        if (model->data(i, SignalListModel::IsTextRole).toBool()) {
            continue;
        }
        const auto id = static_cast<uint16_t>(
            model->data(i, SignalListModel::IdRole).toUInt());
        const QString key = model->data(i, SignalListModel::KeyRole).toString();
        (std::find(ids.begin(), ids.end(), id) != ids.end() ? plotted
                                                            : unplotted)
            << key;
    }
    model->setPlotChoices(plotted, unplotted);
}

inline QStringList namesOf(SignalListModel* model, const std::vector<uint16_t>& ids)
{
    QStringList names;
    for (int r = 0; r < model->rowCount(); ++r) {
        const QModelIndex i = model->index(r);
        const auto id = static_cast<uint16_t>(
            model->data(i, SignalListModel::IdRole).toUInt());
        if (std::find(ids.begin(), ids.end(), id) != ids.end()) {
            names << model->data(i, SignalListModel::NameRole).toString();
        }
    }
    return names;
}

inline QStringList keysOf(SessionBridge& bridge, SignalListModel* model,
                          const std::vector<uint16_t>& ids)
{
    QStringList keys;
    const ecuio_signal_set_t* set =
        ecuio_session_signal_set(bridge.sessionForTesting());
    EXPECT_NE(set, nullptr) << "keysOf needs a connected session";
    if (set == nullptr) {
        return keys;
    }
    std::vector<ecuio_signal_key_t> all(set->count);
    uint32_t count = 0;
    EXPECT_EQ(
        ecuio_signal_set_keys(set, nullptr, all.data(), set->count, &count),
        ECUIO_OK);
    for (int r = 0; r < model->rowCount(); ++r) {
        const auto id = static_cast<uint16_t>(
            model->data(model->index(r), SignalListModel::IdRole).toUInt());
        if (std::find(ids.begin(), ids.end(), id) == ids.end()) {
            continue;
        }
        for (uint32_t i = 0; i < count; ++i) {
            if (set->defs[i].id == id) {
                keys << QString::fromUtf8(all[i].text);
            }
        }
    }
    EXPECT_EQ(keys.size(), static_cast<qsizetype>(ids.size()));
    return keys;
}

inline void buildTestSignalSet(ecuio_signal_def_t (&defs)[2], ecuio_signal_set_t& set)
{
    ecuio_signal_def_t& rpm = defs[0];
    rpm = {};
    rpm.id = 1001;
    strncpy(rpm.name, "Engine_RPM", sizeof(rpm.name) - 1);
    rpm.kind = ECUIO_VALUE_UINT;
    strncpy(rpm.unit, "RPM", sizeof(rpm.unit) - 1);

    ecuio_signal_def_t& temp = defs[1];
    temp = {};
    temp.id = 2001;
    strncpy(temp.name, "Coolant_Temp", sizeof(temp.name) - 1);
    temp.kind = ECUIO_VALUE_INT;
    strncpy(temp.unit, "degC", sizeof(temp.unit) - 1);

    set = {};
    set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    set.count = 2;
    set.defs = defs;
}

#ifdef _WIN32

inline fake_control::Page* fakePage()
{
    return fake_control::create_for_this_process();
}

class FakeEnvArm
{
public:
    FakeEnvArm(const char* name, const char* value) : m_name(name)
    {
        EXPECT_TRUE(fake_control::set(fakePage(), name, value)) << name;
    }
    ~FakeEnvArm() { fake_control::set(fakePage(), m_name, nullptr); }
    FakeEnvArm(const FakeEnvArm&) = delete;
    FakeEnvArm& operator=(const FakeEnvArm&) = delete;

private:
    const char* m_name;
};

struct FakeHooks
{
    FakeHooks() { EXPECT_TRUE(load()); }
    bool load()
    {
        fake_control::Page* page = fakePage();
        if (page == nullptr) return false;
        fake_control::reset(page);
        return true;
    }
    ~FakeHooks()
    {
        if (fakePage() != nullptr) fake_control::reset(fakePage());
    }
    unsigned long disconnect_count() const
    {
        return fake_control::disconnects(fakePage());
    }
};

inline QString fakeUri()
{
    return QStringLiteral("j2534://%1?profile=raw")
        .arg(QString::fromUtf8(FAKE_J2534_DLL_PATH));
}

#endif  // _WIN32

inline int obd2RowOf(uint16_t id)
{
    const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
    for (uint32_t i = 0; i < set->count; ++i) {
        if (set->defs[i].id == id)
            return static_cast<int>(i);
    }
    return -1;
}

class SettingsDirScope
{
public:
    SettingsDirScope() : m_before(qgetenv("HAVNE_SETTINGS_DIR"))
    {
        if (!m_dir.isValid()) {
            throw std::runtime_error("no scratch folder");
        }
        qputenv("HAVNE_SETTINGS_DIR", m_dir.path().toUtf8());
    }
    ~SettingsDirScope() { qputenv("HAVNE_SETTINGS_DIR", m_before); }
    SettingsDirScope(const SettingsDirScope&) = delete;
    SettingsDirScope& operator=(const SettingsDirScope&) = delete;

    bool valid() const { return m_dir.isValid(); }

private:
    QTemporaryDir m_dir;
    QByteArray m_before;
};

inline QByteArray signalFile(const QString& name,
                      const QString& did = QStringLiteral("D100"))
{
    return QStringLiteral(
               R"({"havne_signals":1,"name":"%1","source":{"name":"t"},)"
               R"("ecus":[{"id":"pcm","rx":"7E8"}],"signals":[)"
               R"({"key":"a","name":"A","read":{"service":"22","number":"%2"},)"
               R"("field":{"byte":0,"bits":8}}]})")
        .arg(name, did)
        .toUtf8();
}

inline QString sha256Of(const QByteArray& bytes)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

inline QUrl writeScratch(const QString& folder, const QString& name,
                  const QByteArray& bytes)
{
    QDir().mkpath(folder);
    QFile f(folder + QLatin1Char('/') + name);
    EXPECT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(bytes);
    return QUrl::fromLocalFile(f.fileName());
}

inline bool registered(const char* profile)
{
    const ecuio_signal_set_t* set = nullptr;
    return ecuio_profile_lookup(profile, &set) == ECUIO_OK;
}

inline double liveValue(SessionBridge& bridge, const QString& name)
{
    SignalListModel* model = bridge.signalModel();
    for (int r = 0; r < model->rowCount(); ++r) {
        const QModelIndex i = model->index(r, 0);
        if (model->data(i, SignalListModel::NameRole).toString() == name) {
            if (!model->data(i, SignalListModel::HasValueRole).toBool()) {
                return std::nan("");
            }
            return model->data(i, SignalListModel::ValueRole).toDouble();
        }
    }
    return std::nan("");
}

inline QString recordWithSignalFile(SessionBridge& bridge, const QString& root,
                             const QByteArray& bytes)
{
    const QVariantMap kept = bridge.keepSignalText(
        QString::fromUtf8(bytes), QString(), QString(), QString());
    EXPECT_EQ(kept.value(QStringLiteral("profiles")).toStringList(),
              QStringList{QStringLiteral("plugin.recorded.base")})
        << kept.value(QStringLiteral("words")).toString().toStdString();
    bridge.setRecordingsRootForTesting(root);
    bridge.setRecording(true);
    EXPECT_TRUE(bridge
                    .connectSession(QStringLiteral(
                        "mock://rec?profile=plugin.recorded.base"))
                    .isEmpty());
    EXPECT_TRUE(spinUntil(
        [&bridge]() {
            return !std::isnan(liveValue(bridge, QStringLiteral("A")));
        },
        5000));
    EXPECT_TRUE(disconnectAndWait(bridge));
    bridge.setRecording(false);
    const QStringList folders = recordingFolders(root);
    EXPECT_EQ(folders.size(), 1);
    return folders.isEmpty() ? QString()
                             : root + QLatin1Char('/') + folders.first();
}

inline int removeEveryPlugin(SessionBridge& bridge)
{
    int gone = 0;
    for (const QVariant& p : bridge.plugins()) {
        gone += bridge
                        .removePlugin(
                            p.toMap().value(QStringLiteral("sha256")).toString())
                        .value(QStringLiteral("ok"))
                        .toBool()
                    ? 1
                    : 0;
    }
    return gone;
}

inline QString replayFolder(SessionBridge& bridge, const QString& folder,
                     bool expectValue = true)
{
    const QString uri =
        SessionBridge::replayUriFor(
            folder, QStringLiteral("mock://rec?profile=plugin.recorded.base")) +
        QStringLiteral("&speed=max");
    const QString err = bridge.connectSession(uri);
    if (err.isEmpty() && expectValue) {
        EXPECT_TRUE(spinUntil(
            [&bridge]() {
                return !std::isnan(liveValue(bridge, QStringLiteral("A")));
            },
            5000))
            << "signal A decoded in the replay";
    }
    return err;
}

inline QByteArray mockConditions()
{
    return QByteArray(
        R"({"havne_conditions":1,"name":"Bridge test","conditions":[)"
        R"({"key":"stopped","name":"Engine stopped",)"
        R"("when":{"signal":["id:1001"],"unit":"RPM","below":300},)"
        R"("alert":{"level":"warning","banner":true}},)"
        R"({"key":"cold","name":"Coolant cold",)"
        R"("when":{"signal":["id:2001"],"unit":")"
        "\xC2\xB0"
        R"(C","above":-100},)"
        R"("alert":{"level":"danger","sound":true}},)"
        R"({"key":"fast","name":"Moving",)"
        R"("when":{"signal":["id:3001"],"unit":"km/h","above":250},)"
        R"("mark":true}]})");
}
