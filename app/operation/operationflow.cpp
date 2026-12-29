#include "operationflow.h"

#include "bridge/bridgetext.h"
#include "consentflow.h"
#include "operation/confirm_lines.h"   /* cli/ */
#include "operation/dump_lines.h"      /* cli/ */
#include "operation/operation_words.h" /* cli/ */

#include "ecuio/dump.h"
#include "ecuio/profile.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QMetaObject>
#include <QPointer>
#include <QThread>
#include <QThreadPool>
#include <QTimer>

#include <cstring>
#include <utility>
#include <vector>

namespace {

constexpr int kRetryMs = 250;
constexpr uint32_t kMaxCandidates = 16;

bool planAt(const ecuio_plugin_t* p, uint32_t i, ecuio_plugin_operation_t* o)
{
    *o = ecuio_plugin_operation_t{};
    o->struct_size = sizeof *o;
    return p != nullptr && ecuio_plugin_operation(p, i, o) == ECUIO_OK;
}

QString hexOf(const uint8_t* bytes, size_t n)
{
    return QString::fromLatin1(
        QByteArray(reinterpret_cast<const char*>(bytes), static_cast<int>(n))
            .toHex());
}

QVariantMap pluginRow(const ecuio_plugin_t* p)
{
    ecuio_plugin_info_t info{};
    info.struct_size = sizeof info;
    ecuio_plugin_fingerprint_t print{};
    print.struct_size = sizeof print;
    if (p == nullptr || ecuio_plugin_info(p, &info) != ECUIO_OK ||
        ecuio_plugin_fingerprint(p, &print) != ECUIO_OK) {
        return {};
    }
    return {
        {QStringLiteral("fingerprint"),
         hexOf(print.fingerprint, sizeof print.fingerprint)},
        {QStringLiteral("name"),
         QString::fromUtf8(info.name, static_cast<int>(strnlen(
                                          info.name, sizeof info.name)))},
    };
}

uint32_t confirmOf(const ecuio_plugin_t* p, uint32_t i)
{
    uint32_t c = 0;
    return p != nullptr && ecuio_plugin_operation_confirm(p, i, &c) == ECUIO_OK
               ? c
               : 0u;
}

bool kindOf(const QString& kind, cli::Confirm* c)
{
    static const struct {
        const char* word;
        cli::Confirm confirm;
    } kKinds[] = {
        {"dump", cli::Confirm::dump},
        {"flash", cli::Confirm::flash},
        {"restore", cli::Confirm::restore_copy},
        {"restore_file", cli::Confirm::restore_file},
        {"flash_file", cli::Confirm::restore_file},
        {"recover", cli::Confirm::recovery},
    };
    for (const auto& k : kKinds) {
        if (kind == QLatin1String(k.word)) {
            *c = k.confirm;
            return true;
        }
    }
    return false;
}

QVariantMap answer(bool ok, const QString& words)
{
    return {{QStringLiteral("ok"), ok}, {QStringLiteral("words"), words}};
}

uint32_t shownChecks(uint32_t checks)
{
    uint32_t out = 0;
    for (const cli::DumpWarning& d : cli::kDumpWarnings) {
        if (d.bit != ECUIO_OPERATION_CHECK_DFI_CLAIMED &&
            d.bit != ECUIO_OPERATION_CHECK_IDENT_MATCHED &&
            d.bit != ECUIO_OPERATION_CHECK_READ_BACK &&
            !cli::dump_bit_is_phase(d.bit)) {
            out |= checks & d.bit;
        }
    }
    return out;
}

QStringList warningWords(uint32_t warned, const ecuio_operation_state_t& s)
{
    QStringList out;
    for (const cli::DumpWarning& d : cli::kDumpWarnings) {
        if ((warned & d.bit) != 0) {
            out << QString::fromStdString(cli::dump_warning_words(d.bit, s));
        }
    }
    return out;
}

QVariantMap stateMap(const ecuio_operation_state_t& s, uint32_t warned)
{
    return {
        {QStringLiteral("warnings"), warningWords(warned, s)},
        {QStringLiteral("phase"),
         QString::fromLatin1(cli::dump_phase_word(s.phase))},
        {QStringLiteral("end"),
         s.end == ECUIO_OPERATION_END_NONE
             ? QString()
             : QString::fromLatin1(cli::dump_end_word(s.end))},
        {QStringLiteral("percent"), cli::dump_percent(s)},
        {QStringLiteral("sectors"), s.sectors},
        {QStringLiteral("sectorsDone"), s.sectors_done},
        {QStringLiteral("waitingMs"), s.waiting_ms},
        {QStringLiteral("pastFloor"),
         (s.checks & ECUIO_OPERATION_CHECK_PAST_FLOOR) != 0},
        {QStringLiteral("name"),
         QString::fromUtf8(s.name,
                           static_cast<int>(strnlen(s.name, sizeof s.name)))},
        {QStringLiteral("words"),
         QString::fromUtf8(s.words,
                           static_cast<int>(strnlen(s.words, sizeof s.words)))},
        {QStringLiteral("whole"),
         QString::fromStdString(cli::write_whole_words(s.end, s.checks))},
        {QStringLiteral("sectorsWhole"),
         s.sectors > 0 && s.sectors_done >= s.sectors},
    };
}

QString recoveryWord(uint32_t state)
{
    return state == ECUIO_RECOVERY_UNREADABLE ? QStringLiteral("unreadable")
                                              : QStringLiteral("needed");
}

bool picksCandidate(const QVariantMap& ask)
{
    return ask.value(QStringLiteral("kind")).toString() ==
               QLatin1String("recover") &&
           ask.value(QStringLiteral("candidate"), -1).toInt() >= 0;
}

QVariantMap candidateRow(const ecuio_recovery_candidate_t& k, uint32_t channel,
                         uint32_t index, const QString& ecu, const QString& vin,
                         const QString& salt)
{
    const ecuio_module_recovery_t& r = k.recovery;
    const QString key =
        vin.isEmpty() || salt.isEmpty()
            ? QString()
            : QString::fromLatin1(
                  QCryptographicHash::hash((salt + vin).toUtf8(),
                                           QCryptographicHash::Sha256)
                      .toHex());
    return {
        {QStringLiteral("channel"), channel},
        {QStringLiteral("index"), index},
        {QStringLiteral("ecu"), ecu},
        {QStringLiteral("vinKey"), key},
        {QStringLiteral("vinKnown"), !vin.isEmpty()},
        {QStringLiteral("utc"), static_cast<qlonglong>(k.utc)},
        {QStringLiteral("pins"), k.pins},
        {QStringLiteral("state"), recoveryWord(r.state)},
        {QStringLiteral("restore"), (r.flags & ECUIO_RECOVERY_RESTORE) != 0},
        {QStringLiteral("nothingErased"),
         (r.flags & ECUIO_RECOVERY_NOTHING_ERASED) != 0},
        {QStringLiteral("sectors"), r.sectors},
        {QStringLiteral("sectorsWritten"), r.sectors_written},
        {QStringLiteral("journal"),
         QString::fromUtf8(k.journal, static_cast<int>(strnlen(
                                          k.journal, sizeof k.journal)))},
        {QStringLiteral("part"),
         QString::fromUtf8(k.part,
                           static_cast<int>(strnlen(k.part, sizeof k.part)))},
        {QStringLiteral("hardware"),
         QString::fromUtf8(k.hardware, static_cast<int>(strnlen(
                                           k.hardware, sizeof k.hardware)))},
        {QStringLiteral("ecuName"),
         QString::fromUtf8(k.ecu_name, static_cast<int>(strnlen(
                                           k.ecu_name, sizeof k.ecu_name)))},
        {QStringLiteral("file"),
         QString::fromUtf8(k.file,
                           static_cast<int>(strnlen(k.file, sizeof k.file)))},
        {QStringLiteral("fingerprint"),
         hexOf(k.fingerprint, sizeof k.fingerprint)},
        {QStringLiteral("image"),
         QString::fromUtf8(r.image,
                           static_cast<int>(strnlen(r.image, sizeof r.image)))},
        {QStringLiteral("words"),
         QString::fromUtf8(r.words,
                           static_cast<int>(strnlen(r.words, sizeof r.words)))},
    };
}

uint32_t requestFlags(const QVariantMap& ask, uint32_t flags)
{
    const QString kind = ask.value(QStringLiteral("kind")).toString();
    if (ask.value(QStringLiteral("sameCar")).toBool() &&
        (kind == QLatin1String("recover") || kind == QLatin1String("flash") ||
         kind == QLatin1String("flash_file"))) {
        flags |= ECUIO_OPERATION_SAME_CAR;
    }
    if (kind == QLatin1String("recover")) {
        return flags | ECUIO_OPERATION_RECOVER |
               (picksCandidate(ask) ? ECUIO_OPERATION_RECOVER_CANDIDATE : 0u) |
               (ask.value(QStringLiteral("raw")).toBool()
                    ? ECUIO_OPERATION_RAW_IMAGE
                    : 0u);
    }
    if (kind == QLatin1String("flash_file") &&
        ask.value(QStringLiteral("ownRestore")).toBool()) {
        return flags | ECUIO_OPERATION_OWN_RESTORE;
    }
    if (kind == QLatin1String("flash") &&
        ask.value(QStringLiteral("ownRestore")).toBool()) {
        const bool named =
            !ask.value(QStringLiteral("image")).toString().isEmpty();
        return flags | ECUIO_OPERATION_OWN_RESTORE |
               (named ? ECUIO_OPERATION_RAW_IMAGE : 0u);
    }
    if (kind == QLatin1String("restore_file")) {
        return flags | ECUIO_OPERATION_RAW_IMAGE;
    }
    return flags;
}

bool fileAsk(const QString& kind, const QVariantMap& ask)
{
    return kind == QLatin1String("flash_file") ||
           kind == QLatin1String("restore_file") ||
           (kind == QLatin1String("recover") &&
            ask.value(QStringLiteral("raw")).toBool());
}

ecuio_status_t startOn(ecuio_session_t* s, const QVariantMap& ask,
                       uint32_t flags, const QByteArray& folder)
{
    ecuio_operation_request_t r{};
    r.struct_size = sizeof r;
    r.operation = ask.value(QStringLiteral("index")).toUInt();
    r.flags = flags;
    r.candidate = picksCandidate(ask)
                      ? ask.value(QStringLiteral("candidate")).toUInt()
                      : 0u;
    const QString kind = ask.value(QStringLiteral("kind")).toString();
    const QByteArray image =
        ask.value(QStringLiteral("image")).toString().toUtf8();
    if (kind == QLatin1String("dump")) {
        return ecuio_session_operation_start(s, &r, folder.constData());
    }
    if (fileAsk(kind, ask)) {
        const QByteArray sha =
            ask.value(QStringLiteral("sha256")).toString().toLatin1();
        return ecuio_session_operation_flash_file(
            s, &r, folder.constData(), image.constData(), sha.constData(),
            nullptr, nullptr);
    }
    if (kind == QLatin1String("recover")) {
        return image.isEmpty()
                   ? ecuio_session_operation_start_from(
                         s, &r, folder.constData(), nullptr)
                   : ecuio_session_operation_restore(
                         s, &r, folder.constData(), image.constData(), nullptr);
    }
    if (kind == QLatin1String("flash")) {
        return ecuio_session_operation_start_from(
            s, &r, folder.constData(),
            image.isEmpty() ? nullptr : image.constData());
    }
    return ecuio_session_operation_restore(s, &r, folder.constData(),
                                           image.constData(), nullptr);
}

} // namespace

OperationFlow::OperationFlow(QObject* parent) : QObject(parent)
{
    m_copyPool.setMaxThreadCount(1);
    m_journalPool.setMaxThreadCount(1);
}

QString OperationFlow::folder()
{
    return ConsentFlow::storePath("backups");
}

void OperationFlow::begin(ecuio_session_t* session,
                          const ecuio_plugin_t* plugin, uint32_t channels,
                          const QStringList& choose)
{
    m_choose = choose;
    m_live->store(++m_sessions);
    m_session = session;
    m_plugin = plugin;
    m_channels = channels;
    m_last = ecuio_operation_state_t{};
    m_warned = 0;
    readPlans();
    readHeld();
    refreshCopies();
    poll();
}

void OperationFlow::end()
{
    m_live->store(++m_sessions);
    m_session = nullptr;
    m_plugin = nullptr;
    m_channels = 0;
    m_running = m_starting = m_cancelAsked = false;
    m_last = ecuio_operation_state_t{};
    m_warned = 0;
    m_plans.clear();
    m_pluginRow.clear();
    m_state.clear();
    m_held.clear();
    m_candidates.clear();
    emit plansChanged();
    emit stateChanged();
    emit heldChanged();
    emit candidatesChanged();
}

void OperationFlow::readPlans()
{
    m_plans.clear();
    m_pluginRow = pluginRow(m_plugin);
    if (m_plugin == nullptr && !m_choose.isEmpty()) {
        m_pluginRow.insert(QStringLiteral("choose"), m_choose);
    }
    uint32_t count = 0;
    ecuio_plugin_info_t info{};
    info.struct_size = sizeof info;
    if (m_plugin != nullptr && ecuio_plugin_info(m_plugin, &info) == ECUIO_OK &&
        (info.tiers & ECUIO_PLUGIN_TIER_OPERATION) != 0 &&
        ecuio_plugin_operation_count(m_plugin, &count) == ECUIO_OK) {
        for (uint32_t i = 0; i < count; ++i) {
            ecuio_plugin_operation_t o;
            if (!planAt(m_plugin, i, &o)) {
                continue;
            }
            ecuio_plugin_operation_flash_t f{};
            f.struct_size = sizeof f;
            const bool flash =
                o.kind == ECUIO_OPERATION_KIND_FLASH &&
                ecuio_plugin_operation_flash(m_plugin, i, &f) == ECUIO_OK;
            m_plans.append(QVariantMap{
                {QStringLiteral("index"), i},
                {QStringLiteral("id"),
                 QString::fromUtf8(
                     o.id, static_cast<int>(strnlen(o.id, sizeof o.id)))},
                {QStringLiteral("title"),
                 QString::fromUtf8(o.title, static_cast<int>(strnlen(
                                                o.title, sizeof o.title)))},
                {QStringLiteral("kind"),
                 flash ? QStringLiteral("flash") : QStringLiteral("dump")},
                {QStringLiteral("writes"), o.kind != ECUIO_OPERATION_KIND_DUMP},
                {QStringLiteral("ecu"), bridgetext::hexId(o.rx_id)},
                {QStringLiteral("restores"),
                 flash && (f.flags & ECUIO_OPERATION_FLASH_RESTORE) != 0},
                {QStringLiteral("restoreOnly"),
                 flash && (f.flags & ECUIO_OPERATION_FLASH_RESTORE_ONLY) != 0},
                {QStringLiteral("overwriteSafe"),
                 flash &&
                     (f.flags & ECUIO_OPERATION_FLASH_OVERWRITE_SAFE) != 0},
            });
        }
    }
    emit plansChanged();
}

void OperationFlow::readHeld()
{
    QVariantList held;
    for (uint32_t c = 0; m_session != nullptr && c < m_channels; ++c) {
        ecuio_module_recovery_t r{};
        r.struct_size = sizeof r;
        if (ecuio_session_get_module_recovery(m_session, c, &r) != ECUIO_OK ||
            (r.state != ECUIO_RECOVERY_NEEDED &&
             r.state != ECUIO_RECOVERY_UNREADABLE)) {
            continue;
        }
        ecuio_channel_decl_t d{};
        (void)ecuio_session_get_module(m_session, c, &d);
        held.append(QVariantMap{
            {QStringLiteral("channel"), c},
            {QStringLiteral("ecu"), bridgetext::hexId(d.rx_id)},
            {QStringLiteral("state"), recoveryWord(r.state)},
            {QStringLiteral("restore"),
             (r.flags & ECUIO_RECOVERY_RESTORE) != 0},
            {QStringLiteral("sameCar"),
             (r.flags & ECUIO_RECOVERY_SAME_CAR) != 0},
            {QStringLiteral("operation"),
             r.operation == UINT32_MAX ? -1 : static_cast<int>(r.operation)},
            {QStringLiteral("image"),
             QString::fromUtf8(
                 r.image, static_cast<int>(strnlen(r.image, sizeof r.image)))},
            {QStringLiteral("words"),
             QString::fromUtf8(
                 r.words, static_cast<int>(strnlen(r.words, sizeof r.words)))},
        });
    }
    if (held != m_held) {
        m_held = std::move(held);
        emit heldChanged();
    }
    readCandidates();
}

void OperationFlow::setVinSalt(const QString& salt)
{
    if (salt == m_salt) {
        return;
    }
    m_salt = salt;
    readCandidates();
    refreshJournals();
}

void OperationFlow::readCandidates()
{
    QVariantList rows;
    for (uint32_t c = 0; m_session != nullptr && c < m_channels; ++c) {
        ecuio_channel_decl_t d{};
        (void)ecuio_session_get_module(m_session, c, &d);
        for (uint32_t i = 0; i < kMaxCandidates; ++i) {
            ecuio_recovery_candidate_t k{};
            k.struct_size = sizeof k;
            if (ecuio_session_get_recovery_candidate(m_session, c, i, &k) !=
                ECUIO_OK) {
                break;
            }
            const QString vin = QString::fromLatin1(
                k.vin, static_cast<int>(strnlen(k.vin, sizeof k.vin)));
            rows.append(
                candidateRow(k, c, i, bridgetext::hexId(d.rx_id), vin, m_salt));
        }
    }
    if (rows != m_candidates) {
        m_candidates = std::move(rows);
        emit candidatesChanged();
    }
}

bool OperationFlow::writing() const
{
    return m_running && (m_last.checks & ECUIO_OPERATION_CHECK_PAST_FLOOR) != 0;
}

bool OperationFlow::stopForClose()
{
    if (m_starting) {
        m_cancelAsked = true;
        m_startStop->store(true);
    }
    return m_session != nullptr && ecuio_session_operation_cancel_clean(
                                       m_session) == ECUIO_ERR_IN_USE;
}

bool OperationFlow::stopForEndQuery()
{
    return m_flash && stopForClose();
}

QVariantList OperationFlow::confirmFor(int index, const QString& kind) const
{
    cli::Confirm c{};
    ecuio_plugin_operation_t o;
    if (index < 0 || !kindOf(kind, &c) ||
        !planAt(m_plugin, static_cast<uint32_t>(index), &o)) {
        return {};
    }
    ecuio_channel_conversation_t r{};
    for (uint32_t ch = 0; m_session != nullptr && ch < m_channels; ++ch) {
        ecuio_channel_decl_t d{};
        if (ecuio_session_get_module(m_session, ch, &d) == ECUIO_OK &&
            d.rx_id == o.rx_id) {
            (void)ecuio_session_get_channel_conversation(m_session, ch, &r);
        }
    }
    QVariantList lines;
    for (const cli::ConfirmLine& l : cli::confirm_lines(
             c, o.unlock_sessions, r.failed,
             confirmOf(m_plugin, static_cast<uint32_t>(index)) |
                 ECUIO_CONFIRM_CLEAR_CAUSED)) {
        lines.append(QVariantMap{
            {QStringLiteral("key"), QString::fromStdString(l.key)},
            {QStringLiteral("words"), QString::fromStdString(l.words)},
            {QStringLiteral("action"), l.action},
            {QStringLiteral("heading"), QString::fromStdString(l.heading)},
        });
    }
    return lines;
}

QVariantMap OperationFlow::start(const QVariantMap& ask)
{
    cli::Confirm c{};
    ecuio_plugin_operation_t o{};
    const int index = ask.value(QStringLiteral("index"), -1).toInt();
    if (m_session == nullptr || !m_post) {
        return answer(false, QStringLiteral("Not connected"));
    }
    if (running()) {
        return answer(false, QStringLiteral("A run is under way"));
    }
    if (index < 0 || !planAt(m_plugin, static_cast<uint32_t>(index), &o) ||
        !kindOf(ask.value(QStringLiteral("kind")).toString(), &c)) {
        return answer(false,
                      QStringLiteral("The plugin declares no such plan"));
    }
    if ((o.kind == ECUIO_OPERATION_KIND_FLASH) != (c != cli::Confirm::dump)) {
        return answer(false, c == cli::Confirm::dump
                                 ? QStringLiteral("The plan is a flash, not "
                                                  "a copy")
                                 : QStringLiteral("The plan is a copy, not "
                                                  "a write"));
    }
    if (!ask.value(QStringLiteral("confirmed")).toBool()) {
        return answer(
            false,
            QStringLiteral("Not confirmed: nothing was asked of the module"));
    }
    m_plan =
        QString::fromUtf8(o.id, static_cast<int>(strnlen(o.id, sizeof o.id)));
    m_flash = o.kind == ECUIO_OPERATION_KIND_FLASH;
    m_starting = true;
    m_cancelAsked = false;
    m_startStop->store(false);
    m_since.start();
    m_last = ecuio_operation_state_t{};
    m_state.clear();
    m_warned = 0;
    emit stateChanged();
    launch(ask, m_sessions);
    return answer(true, QStringLiteral("Starting"));
}

void OperationFlow::launch(const QVariantMap& ask, uint32_t session)
{
    const uint32_t index = ask.value(QStringLiteral("index")).toUInt();
    const bool clears =
        (confirmOf(m_plugin, index) &
         (ECUIO_CONFIRM_CLEAR | ECUIO_CONFIRM_CLEAR_EVERY |
          ECUIO_CONFIRM_CLEAR_MODULES)) != 0;
    const uint32_t flags =
        ECUIO_OPERATION_MAY_UNLOCK |
        (ask.value(QStringLiteral("parked")).toBool() ? ECUIO_OPERATION_PARKED
                                                      : 0u) |
        (ask.value(QStringLiteral("battery")).toBool()
             ? ECUIO_OPERATION_BATTERY_SUPPORT
             : 0u) |
        (clears ? ECUIO_OPERATION_MAY_CLEAR : 0u) |
        ECUIO_OPERATION_MAY_CLEAR_CAUSED;
    ecuio_session_t* s = m_session;
    const QByteArray folder = OperationFlow::folder().toUtf8();
    const std::shared_ptr<std::atomic<uint32_t>> live = m_live;
    const std::shared_ptr<std::atomic<bool>> stop = m_startStop;
    m_post(
        [this, s, ask, flags, folder, live, stop, session]() {
            if (live->load() != session) {
                return QVariantMap{};
            }
            if (stop->load()) {
                return QVariantMap{
                    {QStringLiteral("rc"), static_cast<int>(ECUIO_ERR_CANCELED)}};
            }
            m_startThread.store(QThread::currentThreadId());
            QDir().mkpath(QString::fromUtf8(folder));
            const uint32_t sent = requestFlags(ask, flags);
            m_startFlags.store(sent);
            m_startCandidate.store(
                picksCandidate(ask)
                    ? ask.value(QStringLiteral("candidate")).toInt()
                    : -1);
            const ecuio_status_t rc = startOn(s, ask, sent, folder);
            if (rc == ECUIO_OK && stop->load()) {
                ecuio_session_operation_cancel_clean(s);
            }
            return QVariantMap{
                {QStringLiteral("rc"), static_cast<int>(rc)},
                {QStringLiteral("words"),
                 rc == ECUIO_OK ? QString()
                                : QString::fromUtf8(ecuio_last_error_detail())},
            };
        },
        [self = QPointer<OperationFlow>(this), ask,
         session](const QVariantMap& r) {
            if (self) {
                self->answered(ask, session, r);
            }
        });
}

void OperationFlow::answered(const QVariantMap& ask, uint32_t session,
                             const QVariantMap& r)
{
    if (session != m_sessions || !m_starting) {
        return;
    }
    const auto rc =
        static_cast<ecuio_status_t>(r.value(QStringLiteral("rc")).toInt());
    if (rc == ECUIO_ERR_TOO_SOON && !m_cancelAsked &&
        m_since.elapsed() < StartWaitMs) {
        QTimer::singleShot(kRetryMs, this, [this, ask, session]() {
            if (session == m_sessions && m_starting) {
                launch(ask, session);
            }
        });
        return;
    }
    m_starting = false;
    if (rc != ECUIO_OK) {
        QString words = r.value(QStringLiteral("words")).toString();
        if (m_cancelAsked) {
            words = QStringLiteral("canceled before it started");
        } else if (words.isEmpty()) {
            words = QString::fromUtf8(ecuio_status_string(rc));
        }
        log(QStringLiteral("Operation %1 not started: %2").arg(m_plan, words));
        readCandidates();
        emit stateChanged();
        emit started(false, words);
        return;
    }
    m_warned = 0;
    m_running = true;
    log(QStringLiteral("Operation %1 started").arg(m_plan));
    emit stateChanged();
    emit started(true, QString());
    if (m_cancelAsked) {
        cancel();
    }
    poll();
}

QVariantMap OperationFlow::cancel()
{
    if (m_starting) {
        m_cancelAsked = true;
        return answer(true, QStringLiteral("Stopping once it starts"));
    }
    if (!m_running || m_session == nullptr) {
        return answer(false, QStringLiteral("No run is under way"));
    }
    if (ecuio_session_operation_cancel_clean(m_session) == ECUIO_ERR_IN_USE) {
        QVariantMap refused =
            answer(false, QString::fromLatin1(cli::kPastFloorWords));
        refused.insert(QStringLiteral("pastFloor"), true);
        return refused;
    }
    return answer(true, QStringLiteral("Stopping once the request that is out "
                                       "has ended"));
}

void OperationFlow::poll()
{
    if (m_session == nullptr) {
        return;
    }
    ecuio_operation_state_t s{};
    s.struct_size = sizeof s;
    if (ecuio_session_get_operation(m_session, &s) != ECUIO_OK) {
        return;
    }
    // NOLINTNEXTLINE(bugprone-suspicious-memory-comparison)
    readHeld();
    if (!m_starting && std::memcmp(&s, &m_last, sizeof s) != 0) {
        m_last = s;
        m_warned |= shownChecks(s.checks);
        m_state = stateMap(s, m_warned);
        emit stateChanged();
    }
    if (m_running && (s.phase == ECUIO_OPERATION_PHASE_DONE ||
                      s.end != ECUIO_OPERATION_END_NONE)) {
        finish();
    }
}

void OperationFlow::logCodes()
{
    for (uint32_t i = 0; m_session != nullptr && i < m_last.codes; ++i) {
        ecuio_operation_code_t c{};
        c.struct_size = sizeof c;
        if (ecuio_session_get_operation_code(m_session, i, &c) != ECUIO_OK) {
            return;
        }
        char buf[cli::kDumpLineBytes];
        cli::Line l(buf, sizeof buf);
        cli::caused_line(l, c);
        log(QStringLiteral("Operation %1 code: %2")
                .arg(m_plan, QString::fromUtf8(l.data(),
                                               static_cast<int>(l.size()))));
    }
}

void OperationFlow::finish()
{
    m_running = false;
    logCodes();
    const QString end = m_state.value(QStringLiteral("end")).toString();
    const QString words = m_state.value(QStringLiteral("words")).toString();
    log(words.isEmpty()
            ? QStringLiteral("Operation %1 ended: %2").arg(m_plan, end)
            : QStringLiteral("Operation %1 ended: %2: %3")
                  .arg(m_plan, end, words));
    readHeld();
    refreshCopies();
    refreshJournals();
    emit stateChanged();
    emit ended(end, words);
}

void OperationFlow::refreshCopies()
{
    const QByteArray dir = folder().toUtf8();
    QPointer<OperationFlow> self(this);
    const uint32_t asked = ++m_copiesAsked;
    m_copyPool.start([self, dir, asked]() {
        size_t count = 0;
        std::vector<ecuio_dump_entry_t> rows;
        if (ecuio_dump_list(dir.constData(), nullptr, 0, &count) == ECUIO_OK &&
            count > 0) {
            rows.resize(count);
            if (ecuio_dump_list(dir.constData(), rows.data(), rows.size(),
                                &count) != ECUIO_OK) {
                rows.clear();
            }
            rows.resize(std::min(count, rows.size()));
        }
        QVariantList list;
        for (const ecuio_dump_entry_t& e : rows) {
            list.append(QVariantMap{
                {QStringLiteral("name"),
                 QString::fromUtf8(
                     e.name, static_cast<int>(strnlen(e.name, sizeof e.name)))},
                {QStringLiteral("copy"), e.state == ECUIO_DUMP_STATE_COPY},
                {QStringLiteral("unfinished"),
                 e.state == ECUIO_DUMP_STATE_UNFINISHED},
                {QStringLiteral("ecu"), bridgetext::hexId(e.rx_id)},
                {QStringLiteral("utc"), static_cast<qulonglong>(e.utc)},
                {QStringLiteral("imageBytes"),
                 static_cast<qulonglong>(e.image_bytes)},
                {QStringLiteral("writesBefore"), e.writes_before},
                {QStringLiteral("words"),
                 QString::fromUtf8(e.words, static_cast<int>(strnlen(
                                                e.words, sizeof e.words)))},
            });
        }
        QCoreApplication* app = QCoreApplication::instance();
        if (app == nullptr) {
            return;
        }
        QMetaObject::invokeMethod(
            app,
            [self, list, asked]() {
                if (self && self->m_copiesAsked == asked) {
                    self->m_copies = list;
                    emit self->copiesChanged();
                }
            },
            Qt::QueuedConnection);
    });
}

void OperationFlow::log(const QString& line)
{
    if (m_log) {
        m_log(line);
    }
}
