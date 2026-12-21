#include "sessionbridge.h"
#include "triage_lines.h"

#include <QElapsedTimer>
#include <QTimer>

#include <memory>
#include <vector>

namespace {

constexpr qint64 kProbeWaitMs = 2000;
constexpr int kPollMs = 20;

}

struct TriageRun {
    ecuio_session_t* session = nullptr;
    std::vector<cli::TriageModule> modules;
    std::vector<uint32_t> pending;
    size_t next = 0;
    uint32_t read_id = 0;
    bool offered = false;
    QElapsedTimer since;
};

void SessionBridge::requestTriage()
{
    if (m_triage != nullptr) {
        return;
    }
    if (!m_connected.load(std::memory_order_acquire) || m_session == nullptr) {
        emit triageTextReady(QString());
        return;
    }
    auto run = std::make_shared<TriageRun>();
    run->session = m_session;
    run->modules.resize(m_channelCount);
    for (uint32_t c = 0; c < m_channelCount; ++c) {
        cli::TriageModule& m = run->modules[c];
        (void)ecuio_session_get_channel_identity(m_session, c, &m.identity);
        (void)ecuio_session_get_channel_diagnostics(m_session, c,
                                                    &m.diagnostics);
        (void)ecuio_session_get_module_codes(m_session, c, &m.codes);
        (void)ecuio_session_get_channel_support(m_session, c, &m.support);
        m.rx_id = m.identity.rx_id != 0 ? m.identity.rx_id : m.support.rx_id;
        if (cli::triage_judge(m, {}).state != cli::TriageState::answering) {
            run->pending.push_back(c);
        }
    }
    run->since.start();
    m_triage = run;
    triageStep();
}

void SessionBridge::triageStep()
{
    const std::shared_ptr<TriageRun> run = m_triage;
    if (run == nullptr) {
        return;
    }
    if (run->session != m_session ||
        !m_connected.load(std::memory_order_acquire)) {
        m_triage.reset();
        emit triageTextReady(QString());
        return;
    }
    const auto wait = [this] {
        QTimer::singleShot(kPollMs, this, [this] { triageStep(); });
    };
    auto a = std::make_unique<ecuio_did_answer_t>();
    const bool have =
        ecuio_session_get_did_answer(run->session, a.get()) == ECUIO_OK;
    const bool busy = have && a->state == ECUIO_DID_READ_WAITING;
    if (run->next < run->pending.size()) {
        cli::TriageModule& m = run->modules[run->pending[run->next]];
        if (run->offered) {
            if (have && a->read_id == run->read_id && !busy) {
                m.probe = a->state;
                m.probe_nrc = static_cast<uint8_t>(a->nrc);
            } else if (run->since.elapsed() < kProbeWaitMs) {
                wait();
                return;
            }
            run->offered = false;
            ++run->next;
        } else if (busy && run->since.elapsed() < kProbeWaitMs) {
            wait();
            return;
        } else if (!busy && ecuio_session_probe_module(
                                run->session, run->pending[run->next],
                                &run->read_id) == ECUIO_OK) {
            run->offered = true;
            run->since.restart();
            wait();
            return;
        } else {
            ++run->next;
        }
        run->since.restart();
        QTimer::singleShot(0, this, [this] { triageStep(); });
        return;
    }
    m_triage.reset();
    emit triageTextReady(
        QString::fromStdString(cli::triage_text(run->modules)));
}
