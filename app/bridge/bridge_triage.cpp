#include "sessionbridge.h"
#include "triage_lines.h"

#include <QElapsedTimer>
#include <QThread>

#include <memory>
#include <vector>

namespace {

constexpr qint64 kProbeWaitMs = 2000;

void probeChannel(ecuio_session_t* s, uint32_t c, cli::TriageModule& m)
{
    uint32_t id = 0;
    if (ecuio_session_probe_module(s, c, &id) != ECUIO_OK) {
        return;
    }
    auto a = std::make_unique<ecuio_did_answer_t>();
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < kProbeWaitMs) {
        if (ecuio_session_get_did_answer(s, a.get()) == ECUIO_OK &&
            a->read_id == id && a->state != ECUIO_DID_READ_WAITING) {
            m.probe = a->state;
            m.probe_nrc = static_cast<uint8_t>(a->nrc);
            return;
        }
        QThread::msleep(10);
    }
}

}

QString SessionBridge::triageText()
{
    if (!m_connected.load(std::memory_order_acquire) || m_session == nullptr) {
        return {};
    }
    std::vector<cli::TriageModule> modules(m_channelCount);
    for (uint32_t c = 0; c < m_channelCount; ++c) {
        cli::TriageModule& m = modules[c];
        (void)ecuio_session_get_channel_identity(m_session, c, &m.identity);
        (void)ecuio_session_get_channel_diagnostics(m_session, c,
                                                    &m.diagnostics);
        (void)ecuio_session_get_module_codes(m_session, c, &m.codes);
        (void)ecuio_session_get_channel_support(m_session, c, &m.support);
        m.rx_id = m.identity.rx_id != 0 ? m.identity.rx_id : m.support.rx_id;
        if (cli::triage_judge(m, {}).state != cli::TriageState::answering) {
            probeChannel(m_session, c, m);
        }
    }
    return QString::fromStdString(cli::triage_text(modules));
}
