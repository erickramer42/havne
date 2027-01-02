
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QEventLoop>
#include <QPointer>
#include <QTcpSocket>

#include <cstdlib>
#include <memory>
#include <vector>

#include "bluetooth/adapterrelay.h"
#include "bluetooth/btconnect.h"
#include "bridge_support.h"

using BtAction = BtConnectRules::Action;

TEST(BridgeTest, BtConnectAnswersEachLinkEvent)
{
    {
        BtConnectRules r;
        EXPECT_EQ(r.open(), BtAction::Connect);
        EXPECT_TRUE(r.connecting());
        EXPECT_EQ(r.connected(), BtAction::ReportOpened);
        EXPECT_TRUE(r.up());
        EXPECT_EQ(r.close(), BtAction::CloseSocket);
        EXPECT_FALSE(r.up());

        EXPECT_EQ(r.open(), BtAction::Connect);
        EXPECT_EQ(r.connectFailed(), BtAction::ReportFailed)
            << "core hears why";
        EXPECT_FALSE(r.connecting());
        EXPECT_FALSE(r.wanted());

        EXPECT_EQ(r.open(), BtAction::Connect);
        EXPECT_EQ(r.connected(), BtAction::ReportOpened);
        EXPECT_EQ(r.lost(), BtAction::ReportFailed) << "a dropped link";
        EXPECT_EQ(r.lost(), BtAction::None) << "told once";
        EXPECT_EQ(r.close(), BtAction::None)
            << "core's close after the failure";
    }
    {
        BtConnectRules r;
        EXPECT_EQ(r.open(), BtAction::Connect);
        EXPECT_EQ(r.close(), BtAction::None);
        EXPECT_EQ(r.connected(), BtAction::CloseSocket);
        EXPECT_FALSE(r.up());
        EXPECT_FALSE(r.connecting());

        EXPECT_EQ(r.open(), BtAction::Connect);
        EXPECT_EQ(r.close(), BtAction::None);
        EXPECT_EQ(r.connectFailed(), BtAction::None);
        EXPECT_EQ(r.open(), BtAction::Connect)
            << "nothing running: a fresh one";
    }
    {
        BtConnectRules r;
        EXPECT_EQ(r.open(), BtAction::Connect);
        EXPECT_EQ(r.close(), BtAction::None);
        EXPECT_EQ(r.open(), BtAction::None);
        EXPECT_EQ(r.connectFailed(), BtAction::Connect);
        EXPECT_TRUE(r.connecting());
        EXPECT_EQ(r.connectFailed(), BtAction::ReportFailed);
        EXPECT_FALSE(r.wanted());
    }
    {
        BtConnectRules r;
        EXPECT_EQ(r.connected(), BtAction::None);
        EXPECT_EQ(r.connectFailed(), BtAction::None);
        EXPECT_EQ(r.lost(), BtAction::None);
        EXPECT_EQ(r.close(), BtAction::None);
        EXPECT_FALSE(r.up());
    }
}

namespace {
struct RelayFakeState {
    int opens = 0;
    int closes = 0;
    QByteArray written;
    RelayAdapter* live = nullptr;
};

class FakeRelayAdapter : public RelayAdapter
{
public:
    explicit FakeRelayAdapter(std::shared_ptr<RelayFakeState> s)
        : m_s(std::move(s))
    {
        m_s->live = this;
    }
    ~FakeRelayAdapter() override { m_s->live = nullptr; }
    void open() override { ++m_s->opens; }
    void write(const QByteArray& bytes) override { m_s->written += bytes; }
    void close() override { ++m_s->closes; }

private:
    std::shared_ptr<RelayFakeState> m_s;
};

struct RelayFixture {
    std::shared_ptr<RelayFakeState> s = std::make_shared<RelayFakeState>();
    QString address;
    AdapterRelay relay;

    RelayFixture()
    {
        relay.setFactory([this](const QString& a) {
            address = a;
            return std::unique_ptr<RelayAdapter>(new FakeRelayAdapter(s));
        });
    }
    QString start() { return relay.start("elm327://bt:00:11:22:33:44:55", 0); }
    void adapterOpens() { s->live->opened(); }
    void adapterSays(const QByteArray& b) { s->live->received(b); }
    void adapterFails(const QString& why) { s->live->failed(why); }
};

std::unique_ptr<QTcpSocket> computerOn(AdapterRelay& relay)
{
    auto c = std::make_unique<QTcpSocket>();
    c->connectToHost(QHostAddress::LocalHost,
                     static_cast<quint16>(relay.port()));
    EXPECT_TRUE(c->waitForConnected(3000)) << c->errorString().toStdString();
    return c;
}

QByteArray readFor(QTcpSocket& c, int want, int timeout_ms = 3000)
{
    QByteArray got;
    spinUntil(
        [&] {
            got += c.readAll();
            return got.size() >= want;
        },
        timeout_ms, 10);
    return got;
}

bool closedFromTheFarSide(QTcpSocket& c, int timeout_ms = 3000)
{
    return spinUntil(
        [&] { return c.state() == QAbstractSocket::UnconnectedState; },
        timeout_ms, 10);
}

} // namespace

TEST(BridgeTest, RelayCarriesOneComputerAndEndsWithItsAdapter)
{
    {
        RelayFixture f;
        ASSERT_EQ(f.start(), QString());
        EXPECT_TRUE(f.relay.running());
        EXPECT_GT(f.relay.port(), 0);
        EXPECT_EQ(f.address, QStringLiteral("00:11:22:33:44:55"));
        EXPECT_EQ(f.s->opens, 1) << "the adapter opens at start";
        f.adapterOpens();
        auto c = computerOn(f.relay);
        ASSERT_TRUE(
            spinUntil([&] { return f.relay.computerConnected(); }, 3000, 10));
        c->write("ATZ\r");
        c->write("ATE0\r");
        ASSERT_TRUE(
            spinUntil([&] { return f.s->written.size() >= 9; }, 3000, 10));
        EXPECT_EQ(f.s->written, QByteArray("ATZ\rATE0\r"));
        f.adapterSays("ELM327 v1.5\r\r>");
        f.adapterSays("OK\r\r>");
        EXPECT_EQ(readFor(*c, 19), QByteArray("ELM327 v1.5\r\r>OK\r\r>"));
        EXPECT_EQ(f.relay.bytesOut(), 9);
        EXPECT_EQ(f.relay.bytesIn(), 19);
    }
    {
        RelayFixture f;
        ASSERT_EQ(f.start(), QString());
        f.adapterOpens();
        auto first = computerOn(f.relay);
        ASSERT_TRUE(
            spinUntil([&] { return f.relay.computerConnected(); }, 3000, 10));
        auto second = computerOn(f.relay);
        EXPECT_TRUE(closedFromTheFarSide(*second));
        first->write("ATZ\r");
        ASSERT_TRUE(
            spinUntil([&] { return f.s->written.size() >= 4; }, 3000, 10));
        EXPECT_EQ(f.s->written, QByteArray("ATZ\r"));
        EXPECT_EQ(first->state(), QAbstractSocket::ConnectedState);
    }
    {
        RelayFixture f;
        ASSERT_EQ(f.start(), QString());
        f.adapterOpens();
        auto c = computerOn(f.relay);
        ASSERT_TRUE(
            spinUntil([&] { return f.relay.computerConnected(); }, 3000, 10));
        f.adapterFails(QStringLiteral("the adapter disconnected"));
        EXPECT_TRUE(closedFromTheFarSide(*c));
        EXPECT_TRUE(f.relay.status().contains(
            QStringLiteral("the adapter disconnected")))
            << f.relay.status().toStdString();
        EXPECT_TRUE(f.relay.running()) << "still listening";
        auto again = computerOn(f.relay);
        ASSERT_TRUE(
            spinUntil([&] { return f.relay.computerConnected(); }, 3000, 10));
        EXPECT_EQ(f.s->opens, 2) << "the next computer opens the adapter";
    }
    {
        RelayFixture f;
        ASSERT_EQ(f.start(), QString());
        f.adapterOpens();
        {
            auto c = computerOn(f.relay);
            ASSERT_TRUE(spinUntil([&] { return f.relay.computerConnected(); },
                                  3000, 10));
            c->disconnectFromHost();
            ASSERT_TRUE(spinUntil([&] { return !f.relay.computerConnected(); },
                                  3000, 10));
        }
        EXPECT_EQ(f.s->closes, 0);
        EXPECT_TRUE(
            f.relay.status().contains(QStringLiteral("waiting for a computer")))
            << f.relay.status().toStdString();
        f.adapterSays("stray\r");
        auto next = computerOn(f.relay);
        ASSERT_TRUE(
            spinUntil([&] { return f.relay.computerConnected(); }, 3000, 10));
        EXPECT_EQ(f.s->opens, 1) << "not opened again";
        next->write("ATZ\r");
        ASSERT_TRUE(
            spinUntil([&] { return f.s->written.size() >= 4; }, 3000, 10));
        f.adapterSays(">");
        EXPECT_EQ(readFor(*next, 1), QByteArray(">")) << "no stray bytes first";
    }
    {
        RelayFixture f;
        ASSERT_EQ(f.start(), QString());
        f.adapterOpens();
        const int port = f.relay.port();
        auto c = computerOn(f.relay);
        ASSERT_TRUE(
            spinUntil([&] { return f.relay.computerConnected(); }, 3000, 10));
        f.relay.stop();
        EXPECT_FALSE(f.relay.running());
        EXPECT_EQ(f.relay.port(), 0);
        EXPECT_EQ(f.s->closes, 1);
        EXPECT_EQ(f.s->live, nullptr) << "the adapter goes with the relay";
        EXPECT_TRUE(closedFromTheFarSide(*c));
        QTcpSocket late;
        late.connectToHost(QHostAddress::LocalHost, static_cast<quint16>(port));
        if (late.waitForConnected(500) && late.localPort() != late.peerPort()) {
            const bool dropped =
                late.state() != QAbstractSocket::ConnectedState ||
                late.waitForDisconnected(1000);
            EXPECT_TRUE(dropped)
                << "something listens on " << port << " (connected from "
                << late.localPort() << ")";
        }
    }
    {
        AdapterRelay none;
        EXPECT_FALSE(none.available());
        EXPECT_FALSE(none.start("elm327://bt:00:11:22:33:44:55", 0).isEmpty());
        EXPECT_FALSE(none.running());

        RelayFixture f;
        for (const char* uri :
             {"elm327://ble:00:11:22:33:44:55", "elm327://COM5",
              "elm327://bt:", "mock://demo", "elm327://192.168.0.10:35000",
              "elm327://BT:00:11:22:33:44:55"}) {
            EXPECT_FALSE(f.relay.start(uri, 0).isEmpty()) << uri;
            EXPECT_FALSE(f.relay.running()) << uri;
        }
        EXPECT_EQ(f.relay.start("elm327://bt:00:11:22:33:44:55", -1),
                  QStringLiteral(
                      "The port must be 0 to 65535 (0: the system picks)"));
        EXPECT_EQ(f.relay.start("elm327://bt:00:11:22:33:44:55", 65536),
                  QStringLiteral(
                      "The port must be 0 to 65535 (0: the system picks)"));
        EXPECT_FALSE(f.relay.running());
        EXPECT_EQ(f.s->opens, 0);
        for (const char* uri :
             {"dvi://ble:00:11:22:33:44:55", "dvi://COM5", "dvi://bt:"}) {
            EXPECT_FALSE(f.relay.start(uri, 0).isEmpty()) << uri;
            EXPECT_FALSE(f.relay.running()) << uri;
        }
        ASSERT_EQ(f.relay.start("dvi://bt:00:11:22:33:44:55?baud=500000", 0),
                  QString());
        EXPECT_EQ(f.address, QStringLiteral("00:11:22:33:44:55"))
            << "a dvi:// start relays the same address, its query ignored";
        EXPECT_EQ(f.relay.adapterUri(),
                  QStringLiteral("dvi://bt:00:11:22:33:44:55?baud=500000"));
        f.relay.stop();
        ASSERT_EQ(f.start(), QString());
        EXPECT_FALSE(f.start().isEmpty()) << "one relay at a time";
    }
}