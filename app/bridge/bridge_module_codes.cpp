#include "sessionbridge.h"
#include "bridgetext.h"
#include "enhanced_codes_line.h" /* cli/: havne-cli's enhanced_codes line */

#include <QStringList>

#include <algorithm>
#include <cstring>
#include <numeric>

using namespace bridgetext;

namespace {

constexpr qint64 kStepMs = 15000;
constexpr qint64 kReadingBoundMs = 60000;
constexpr uint8_t kExtendedOnly = 0x7F;

bool readEnded(const ecuio_module_codes_t& r)
{
    return (r.flags & ECUIO_MODULE_CODES_COMPLETE) != 0;
}

bool listCodes(const ecuio_module_codes_t& r)
{
    return readEnded(r) && r.list_outcome == ECUIO_DIAG_ANSWERED;
}

bool moduleClearable(const ecuio_module_codes_t& r)
{
    return readEnded(r) &&
           (r.flags & (ECUIO_MODULE_CODES_READING |
                       ECUIO_MODULE_CODES_CLEARING)) == 0;
}

QString outcomeKey(const ecuio_module_codes_t& r)
{
    if ((r.flags & ECUIO_MODULE_CODES_NOT_OPENED) != 0) {
        return QStringLiteral("not_opened");
    }
    if ((r.flags & ECUIO_MODULE_CODES_COMPLETE) == 0) {
        return QStringLiteral("not_read");
    }
    if (cli::codes_answered_nothing(r) ||
        r.list_outcome == ECUIO_DIAG_UNANSWERED) {
        return QStringLiteral("no_response");
    }
    if (r.list_outcome == ECUIO_DIAG_ANSWERED) {
        return QStringLiteral("answered");
    }
    return r.list_outcome == ECUIO_DIAG_REFUSED ? QStringLiteral("refused")
                                                : QStringLiteral("not_read");
}

QString codeText(const ecuio_module_codes_t& r, uint32_t i)
{
    char text[ECUIO_DTC_UDS_TEXT_LEN + 1] = {};
    (void)ecuio_dtc_format_uds(r.codes[i].code, r.format, text, sizeof text);
    return QString::fromLatin1(text);
}

QStringList emissionsOf(const ecuio_module_codes_t& r, uint32_t i,
                        const ecuio_channel_diagnostics_t& standard)
{
    static const char* const kLists[] = {"stored", "pending", "permanent"};
    const uint32_t bits =
        ecuio_module_code_emissions_lists(&standard, r.codes[i].code, r.format);
    QStringList lists;
    for (uint32_t k = 0; k < 3; ++k) {
        if ((bits & (1u << k)) != 0) {
            lists << QString::fromLatin1(kLists[k]);
        }
    }
    return lists;
}

uint32_t heldOf(const ecuio_module_codes_t& r)
{
    return std::min<uint32_t>(r.held, ECUIO_MODULE_CODES_MAX);
}

} // namespace

QVariantMap
BridgeFormats::moduleCodesEntry(const ecuio_module_codes_t& r,
                                const ecuio_channel_diagnostics_t& standard,
                                const QString& sessionWay, uint32_t units)
{
    QVariantMap m;
    const QString outcome = outcomeKey(r);
    m[QStringLiteral("asked")] = (r.flags & ECUIO_MODULE_CODES_ASKABLE) != 0;
    m[QStringLiteral("reading")] = (r.flags & ECUIO_MODULE_CODES_READING) != 0;
    m[QStringLiteral("complete")] =
        (r.flags & ECUIO_MODULE_CODES_COMPLETE) != 0;
    m[QStringLiteral("outcome")] = outcome;
    const bool refused = outcome == QLatin1String("refused");
    m[QStringLiteral("nrc")] =
        refused ? QStringLiteral("7F 19 %1").arg(hexByte(r.list_nrc))
                : QString();
    m[QStringLiteral("extendedOnly")] = refused && r.list_nrc == kExtendedOnly;
    m[QStringLiteral("sessionWay")] = sessionWay;
    QStringList codes, titles, state, cls;
    QVariantList lamp, emissions;
    const uint32_t held = listCodes(r) ? heldOf(r) : 0;
    for (uint32_t i = 0; i < held; ++i) {
        const uint8_t status = r.codes[i].status;
        codes << codeText(r, i);
        titles << QString::fromLatin1(
            ecuio_dtc_title_uds(r.codes[i].code, r.format));
        state << QString::fromLatin1(ecuio_dtc_status_state(status));
        cls << QString::fromLatin1(ecuio_dtc_status_class(status));
        lamp << (ecuio_dtc_status_lamp(status) != 0);
        emissions << QVariant(emissionsOf(r, i, standard));
    }
    m[QStringLiteral("codes")] = codes;
    m[QStringLiteral("titles")] = titles;
    m[QStringLiteral("state")] = state;
    m[QStringLiteral("cls")] = cls;
    m[QStringLiteral("lamp")] = lamp;
    m[QStringLiteral("emissions")] = emissions;
    m[QStringLiteral("more")] =
        r.reported > held && held > 0 ? r.reported - held : 0;
    const bool clearing = (r.flags & ECUIO_MODULE_CODES_CLEARING) != 0;
    m[QStringLiteral("clearing")] = clearing;
    m[QStringLiteral("clearable")] = moduleClearable(r);
    QString clearNrc;
    m[QStringLiteral("clear")] =
        clearOutcome(r.clear, r.clear_nrc, 0x14, &clearNrc);
    m[QStringLiteral("clearNrc")] = clearNrc;
    m[QStringLiteral("clearRpm")] = static_cast<int>(r.clear_rpm);
    m[QStringLiteral("clearRunning")] =
        (r.flags & ECUIO_MODULE_CODES_CLEAR_RPM) != 0 && r.clear_rpm > 0;
    m[QStringLiteral("clearSpeed")] =
        (r.flags & ECUIO_MODULE_CODES_CLEAR_KMH) != 0
            ? clearSpeedText(r.clear_kmh, units)
            : QString();
    return m;
}

QString
BridgeFormats::moduleCodesText(const ecuio_module_codes_t& r,
                               const ecuio_channel_diagnostics_t& standard,
                               const QString& sessionWay)
{
    const QVariantMap e = moduleCodesEntry(r, standard, sessionWay);
    const QString head =
        QStringLiteral("ECU %1 enhanced codes: ").arg(hexId(r.rx_id));
    const QString outcome = e.value(QStringLiteral("outcome")).toString();
    if (outcome == QLatin1String("no_response")) {
        return head + QStringLiteral("no response");
    }
    if (outcome == QLatin1String("not_opened")) {
        return head + QStringLiteral("not opened");
    }
    if (outcome == QLatin1String("refused")) {
        QString text =
            head + QStringLiteral("refused (%1)")
                       .arg(e.value(QStringLiteral("nrc")).toString());
        if (e.value(QStringLiteral("extendedOnly")).toBool()) {
            text += QStringLiteral(
                ": the module reads its codes only in its extended session");
            if (sessionWay == QLatin1String("consent")) {
                text += QStringLiteral(
                    ", allow the plugin that declares it in Settings, "
                    "Plugins, then connect again");
            } else if (sessionWay == QLatin1String("read")) {
                text += QStringLiteral(
                    ", read one of its signals to open its session");
            } else if (sessionWay == QLatin1String("uri")) {
                text += QStringLiteral(", connect with ?session=03");
            }
        }
        return text;
    }
    const QStringList codes = e.value(QStringLiteral("codes")).toStringList();
    if (codes.isEmpty()) {
        return head + QStringLiteral("none");
    }
    const QStringList state = e.value(QStringLiteral("state")).toStringList();
    const QStringList cls = e.value(QStringLiteral("cls")).toStringList();
    const QVariantList lamp = e.value(QStringLiteral("lamp")).toList();
    const QVariantList emissions =
        e.value(QStringLiteral("emissions")).toList();
    QStringList parts;
    for (int i = 0; i < codes.size(); ++i) {
        QStringList notes;
        if (!cls[i].isEmpty()) {
            notes << cls[i].toLower();
        }
        if (!emissions[i].toStringList().isEmpty()) {
            notes << QStringLiteral("also an emissions code");
        }
        if (lamp[i].toBool()) {
            notes << QStringLiteral("warning lamp requested");
        }
        QString part = codes[i] + QLatin1Char(' ') + state[i].toLower();
        if (!notes.isEmpty()) {
            part +=
                QStringLiteral(" (%1)").arg(notes.join(QStringLiteral(", ")));
        }
        parts << part;
    }
    QString text = head + parts.join(QStringLiteral(", "));
    const uint32_t more = e.value(QStringLiteral("more")).toUInt();
    if (more > 0) {
        text += QStringLiteral(", and %1 more").arg(more);
    }
    return text;
}

QString BridgeFormats::notReachedText(uint32_t count,
                                      const std::vector<uint32_t>& ids)
{
    QStringList named;
    for (const uint32_t id : ids) {
        if (id != 0) {
            named << hexId(id);
        }
    }
    return QStringLiteral("Enhanced codes: %1 not reached%2")
        .arg(count)
        .arg(named.isEmpty() ? QString()
                             : QStringLiteral(" (%1)").arg(
                                   named.join(QStringLiteral(", "))));
}

void SessionBridge::readDiagnostics()
{
    readModuleCodes();
}

void SessionBridge::readModuleCodes()
{
    std::vector<uint32_t> all(m_channelCount);
    std::iota(all.begin(), all.end(), 0u);
    readCodesOfChannels(std::move(all));
}

void SessionBridge::readCodesOfChannels(std::vector<uint32_t> channels)
{
    if (!m_connected.load(std::memory_order_acquire) || m_session == nullptr ||
        m_codesVisit.step != CodesVisit::Step::idle || channels.empty()) {
        return;
    }
    m_codesVisit.queue = std::move(channels);
    m_codesVisit.at = 0;
    m_codesVisit.not_reached = 0;
    m_codesVisit.not_reached_ids.clear();
    m_codesVisit.step = CodesVisit::Step::standard_start;
    emit readingCodesChanged();
    advanceCodesVisit();
}

bool SessionBridge::readingCodes() const
{
    return m_codesVisit.step != CodesVisit::Step::idle;
}

/* One module's pass at a time: its standard codes to their end where the
 * session reads them, then its enhanced codes; a step that outlasts
 * kStepMs leaves the module not reached */
void SessionBridge::advanceCodesVisit()
{
    using Step = CodesVisit::Step;
    CodesVisit& v = m_codesVisit;
    while (v.step != Step::idle) {
        if (m_session == nullptr) {
            v.step = Step::idle;
            emit readingCodesChanged();
            return;
        }
        if (!stepCodesVisit()) {
            return;
        }
        if (v.step == Step::idle && v.not_reached > 0) {
            emit logMessage(
                BridgeFormats::notReachedText(v.not_reached, v.not_reached_ids));
        }
    }
}

void SessionBridge::nextCodesModule()
{
    using Step = CodesVisit::Step;
    CodesVisit& v = m_codesVisit;
    v.step = ++v.at < v.queue.size() ? Step::standard_start : Step::idle;
    if (v.step == Step::idle) {
        emit readingCodesChanged();
    }
}

bool SessionBridge::stepCodesVisit()
{
    using Step = CodesVisit::Step;
    CodesVisit& v = m_codesVisit;
    const uint32_t c = v.queue[v.at];
    ecuio_channel_diagnostics_t d{};
    const bool have =
        ecuio_session_get_channel_diagnostics(m_session, c, &d) == ECUIO_OK;
    const bool late = v.clock.isValid() && v.clock.elapsed() > kStepMs;
    if (v.step == Step::standard_start || v.step == Step::standard_wait) {
        return stepStandardCodes(c, have, d, late);
    }
    const auto missed = [this, &v, c, have, &d]() {
        ++v.not_reached;
        v.not_reached_ids.push_back(have ? d.rx_id : m_codesShown[c].rx_id);
    };
    if (v.step == Step::codes_start) {
        if (ecuio_session_read_module_codes(m_session, c, 0, &v.read_id) !=
            ECUIO_OK) {
            missed();
            nextCodesModule();
            return true;
        }
        v.clock.restart();
        v.step = Step::codes_wait;
        return false;
    }
    ecuio_module_codes_t r{};
    const bool got =
        ecuio_session_get_module_codes(m_session, c, &r) == ECUIO_OK;
    const bool pending = got && (r.flags & ECUIO_MODULE_CODES_READING) != 0 &&
                         v.clock.elapsed() <= kReadingBoundMs;
    if (got && (r.flags & ECUIO_MODULE_CODES_COMPLETE) != 0 &&
        r.read_id >= v.read_id) {
        if ((r.flags & ECUIO_MODULE_CODES_NOT_OPENED) != 0) {
            missed();
        }
    } else if (late && !pending) {
        missed();
    } else {
        return false;
    }
    nextCodesModule();
    return true;
}

bool SessionBridge::stepStandardCodes(uint32_t c, bool have,
                                      const ecuio_channel_diagnostics_t& d,
                                      bool late)
{
    using Step = CodesVisit::Step;
    CodesVisit& v = m_codesVisit;
    if (v.step == Step::standard_start) {
        if (have && (d.flags & ECUIO_DIAG_ASKED) != 0) {
            v.generation = d.generation;
            if (ecuio_session_read_diagnostics_channel(m_session, c) ==
                ECUIO_OK) {
                v.clock.restart();
                v.step = Step::standard_wait;
                return false;
            }
        }
    } else if (have && !late &&
               ((d.flags & ECUIO_DIAG_COMPLETE) == 0 ||
                d.generation == v.generation)) {
        return false;
    }
    v.step = Step::codes_start;
    return true;
}

/* Each module's enhanced-codes report, logged once per read that ends;
 * the page's entries are rebuilt when a report moves */
void SessionBridge::pollModuleCodes()
{
    if (!m_connected.load(std::memory_order_acquire) || m_session == nullptr) {
        return;
    }
    bool changed = false;
    for (uint32_t c = 0; c < m_channelCount; ++c) {
        ecuio_module_codes_t r{};
        if (ecuio_session_get_module_codes(m_session, c, &r) != ECUIO_OK) {
            continue;
        }
        // NOLINTNEXTLINE(bugprone-suspicious-memory-comparison)
        if (memcmp(&r, &m_codesShown[c], sizeof(r)) != 0) {
            m_codesShown[c] = r;
            changed = true;
        }
        if (m_moduleClearAsked[c] && r.generation > m_moduleClearAt[c] &&
            r.clear != ECUIO_CLEAR_NONE &&
            (r.flags & ECUIO_MODULE_CODES_CLEARING) == 0) {
            m_moduleClearAsked[c] = false;
            emit logMessage(moduleClearText(r, m_signalModel->unitSystem()));
            if (r.clear == ECUIO_CLEAR_MOVING ||
                r.clear == ECUIO_CLEAR_NO_VEHICLE_SPEED) {
                m_clearWaiting[c] = true;
                m_clearWaitModule[c] = true;
                m_clearWaitGeneration[c] = r.generation;
                m_clearWaitKmh[c] =
                    (r.flags & ECUIO_MODULE_CODES_CLEAR_KMH) != 0 ? r.clear_kmh
                                                                  : UINT32_MAX;
            }
            emit clearMovingChanged();
        }
        if ((r.flags & ECUIO_MODULE_CODES_COMPLETE) != 0 && r.read_id != 0 &&
            r.read_id != m_codesLogged[c]) {
            m_codesLogged[c] = r.read_id;
            emit logMessage(moduleCodesText(
                r, m_diagnosticsShown[c],
                sessionWay(m_supportReports[c], sessionOffered(m_currentUri))));
        }
    }
    if (changed && m_diagnosticsShownCount > 0) {
        rebuildDiagnostics();
    }
    advanceCodesVisit();
}

QString BridgeFormats::sessionWay(const ecuio_channel_support_t& s,
                                  bool offered)
{
    if (s.session_idle == ECUIO_SESSION_IDLE_NOT_ALLOWED) {
        return QStringLiteral("consent");
    }
    if (s.session_idle == ECUIO_SESSION_IDLE_NOT_READ) {
        return QStringLiteral("read");
    }
    return offered ? QStringLiteral("uri") : QString();
}

bool BridgeFormats::sessionOffered(const QString& uri)
{
    if (profileOfUri(uri) != QLatin1String("uds-generic")) {
        return false;
    }
    const bool adapter = adapterUri(uri);
    const qsizetype q = uri.indexOf(QLatin1Char('?'));
    const QStringList pairs =
        q < 0 ? QStringList() : uri.mid(q + 1).split(QLatin1Char('&'));
    const bool asked =
        std::any_of(pairs.begin(), pairs.end(), [](const QString& p) {
            return p.section(QLatin1Char('='), 0, 0) ==
                   QLatin1String("session");
        });
    return adapter && !asked;
}

void SessionBridge::resetModuleCodes()
{
    std::fill(std::begin(m_codesShown), std::end(m_codesShown),
              ecuio_module_codes_t{});
    std::fill(std::begin(m_codesLogged), std::end(m_codesLogged), 0u);
    std::fill(std::begin(m_moduleClearAsked), std::end(m_moduleClearAsked),
              false);
    m_codesVisit = CodesVisit{};
    emit readingCodesChanged();
}

QByteArray
SessionBridge::clearFileText(const ecuio_channel_diagnostics_t* reports,
                             const uint32_t* channels, uint32_t n) const
{
    ecuio_module_codes_t codes[ECUIO_MAX_CHANNELS];
    for (uint32_t i = 0; i < n; ++i) {
        codes[i] = m_codesShown[channels[i]];
    }
    return diagnosticsFileText(reports, n, codes);
}

QString SessionBridge::clearModuleCodes(int channel)
{
    if (!m_connected.load(std::memory_order_acquire) || m_session == nullptr ||
        channel < 0 || static_cast<uint32_t>(channel) >= m_channelCount) {
        return {};
    }
    const auto c = static_cast<uint32_t>(channel);
    ecuio_module_codes_t r{};
    ecuio_channel_diagnostics_t d{};
    const QString head = QStringLiteral("ECU %1 clear (UDS 14): not sent: ")
                             .arg(hexId(m_codesShown[c].rx_id));
    if (ecuio_session_get_module_codes(m_session, c, &r) != ECUIO_OK ||
        !moduleClearable(r)) {
        emit logMessage(head + QStringLiteral("its codes were not read"));
        return {};
    }
    (void)ecuio_session_get_channel_diagnostics(m_session, c, &d);
    QString shown = saveClearFile(diagnosticsFileText(&d, 1, &r));
    if (shown.isEmpty()) {
        return {};
    }
    m_clearSavedTo = shown;
    std::fill(std::begin(m_clearWaiting), std::end(m_clearWaiting), false);
    emit clearMovingChanged();
    const ecuio_module_clear_t target{c, r.generation, ECUIO_MODULE_CLEAR_ALL,
                                      0};
    const QString before = QString::fromUtf8(ecuio_last_error_detail());
    const ecuio_status_t rc = ecuio_session_clear_module_codes(
        m_session, &target, 1, ECUIO_CLEAR_ALLOW_RUNNING);
    if (rc != ECUIO_OK) {
        const QString said = QString::fromUtf8(ecuio_last_error_detail());
        emit logMessage(head +
                        (rc == ECUIO_ERR_REPORT_CHANGED
                             ? QStringLiteral("the report changed")
                         : said != before && !said.isEmpty()
                             ? said
                             : QString::fromUtf8(ecuio_status_string(rc))));
        return {};
    }
    m_moduleClearAsked[c] = true;
    m_moduleClearAt[c] = r.generation;
    return shown;
}

void SessionBridge::queueModuleCodes(uint32_t channel)
{
    CodesVisit& v = m_codesVisit;
    if ((m_codesShown[channel].flags & ECUIO_MODULE_CODES_ASKABLE) == 0) {
        return;
    }
    if (v.step == CodesVisit::Step::idle) {
        v.queue = {channel};
        v.at = 0;
        v.not_reached = 0;
        v.not_reached_ids.clear();
        v.step = CodesVisit::Step::codes_start;
        emit readingCodesChanged();
        advanceCodesVisit();
    } else if (std::find(v.queue.begin() + static_cast<long>(v.at) + 1,
                         v.queue.end(), channel) == v.queue.end()) {
        v.queue.push_back(channel);
    }
}
