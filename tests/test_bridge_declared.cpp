// Core's internal headers before Qt's: they name members slots and signal
#include "fake_elm327.h"

#include <ecuio/plugin.h>
#include <ecuio/profile.h>
#include <ecuio/signals.h>

#include <gtest/gtest.h>

#include <QDir>
#include <QStringList>

#include "sessionbridge.h"
#include "bridge_support.h"

#include <algorithm>
#include <string>

namespace {

const std::string kDeclaring =
    R"({"havne_signals": 1, "name": "Declaring", "source": {"name": "t"},)"
    R"( "ecus": [{"id": "pcm", "rx": "7E8", "session": "extended"}],)"
    R"( "signals": [{"key": "a", "name": "A", "ecu": "pcm", "read":)"
    R"( {"service": "22", "number": "1E1C"}, "field": {"byte": 0, "bits": 16}}]})";

constexpr char kProfile[] = "user.bridge-declared";

#ifdef _WIN32
constexpr char kPort[] = "COM7";
#else
constexpr char kPort[] = "/dev/fake-elm327";
#endif

struct DeclaredCase {
    SettingsDirScope scope;
    fake_elm327::installed fake;
    ecuio_signal_file_t* file = nullptr;
    QStringList log;

    DeclaredCase()
    {
        EXPECT_EQ(
            ecuio_signal_file_load(kDeclaring.data(), kDeclaring.size(), &file),
            ECUIO_OK)
            << ecuio_last_error_detail();
        EXPECT_EQ(ecuio_profile_register(kProfile, ecuio_signal_file_set(file),
                                         nullptr),
                  ECUIO_OK)
            << ecuio_last_error_detail();
    }
    ~DeclaredCase()
    {
        (void)ecuio_profile_unregister(kProfile);
        ecuio_signal_file_free(file);
    }
    DeclaredCase(const DeclaredCase&) = delete;
    DeclaredCase& operator=(const DeclaredCase&) = delete;

    bool give() const
    {
        const QByteArray at = QDir(qEnvironmentVariable("HAVNE_SETTINGS_DIR"))
                                  .filePath(QStringLiteral("consent.json"))
                                  .toUtf8();
        ecuio_consent_store_t* store = nullptr;
        if (ecuio_consent_store_open(at.constData(), &store) != ECUIO_OK) {
            return false;
        }
        const bool ok = ecuio_consent_store_give_file(
                            store, kDeclaring.data(), kDeclaring.size(),
                            "Declaring.json", 1795132800) == ECUIO_OK;
        ecuio_consent_store_close(store);
        return ok;
    }

    void connect(SessionBridge& bridge)
    {
        QObject::connect(&bridge, &SessionBridge::logMessage,
                         [this](const QString& line) { log << line; });
        const QString uri =
            QStringLiteral("elm327://%1?profile=%2&identify=0&diagnose=0")
                .arg(QLatin1String(kPort), QLatin1String(kProfile));
        EXPECT_EQ(bridge.connectSession(uri), QString());
        EXPECT_TRUE(bridge.connected());
    }

    bool logged(const QString& start) const
    {
        return std::any_of(log.begin(), log.end(), [&](const QString& l) {
            return l.startsWith(start);
        });
    }
};

uint32_t sent(const char* prefix)
{
    uint32_t n = 0;
    fake_elm327::with([&](fake_elm327::adapter& a) { n = a.count(prefix); });
    return n;
}

bool reads(int n)
{
    return spinUntil([&]() { return sent("221E1C") >= uint32_t(n); }, 10000,
                     20);
}

const QString kNoConsent = QStringLiteral(
    "No consent to the part that declares a session for module 0x7e8");

} // namespace

TEST(BridgeTest,
     ADeclaringFilesRecordEntersItsSessionAtConnectAndNoRecordSaysSo)
{
    {
        DeclaredCase k;
        ASSERT_TRUE(k.scope.valid());
        ASSERT_TRUE(k.give()) << ecuio_last_error_detail();
        SessionBridge bridge;
        k.connect(bridge);
        ASSERT_TRUE(reads(3));
        EXPECT_EQ(sent("1003"), 1u);
        EXPECT_FALSE(k.logged(kNoConsent));
        EXPECT_TRUE(disconnectAndWait(bridge));
    }
    {
        DeclaredCase k;
        ASSERT_TRUE(k.scope.valid());
        SessionBridge bridge;
        k.connect(bridge);
        ASSERT_TRUE(reads(3));
        EXPECT_EQ(sent("1003"), 0u);
        EXPECT_EQ(std::count_if(k.log.begin(), k.log.end(),
                                [](const QString& l) {
                                    return l.startsWith(kNoConsent);
                                }),
                  1);
        EXPECT_TRUE(disconnectAndWait(bridge));
    }
}
