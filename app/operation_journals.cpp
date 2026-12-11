#include "operationflow.h"

#include "urlwrite.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QPointer>

#include <cstring>

namespace {

QString textOf(const char* text, size_t cap)
{
    return QString::fromUtf8(text, static_cast<int>(strnlen(text, cap)));
}

QString keyOf(const QString& salt, const QString& vin)
{
    if (salt.isEmpty() || vin.isEmpty()) {
        return {};
    }
    return QString::fromLatin1(
        QCryptographicHash::hash((salt + vin).toUtf8(),
                                 QCryptographicHash::Sha256)
            .toHex());
}

QVariantMap rowOf(const ecuio_journal_entry_t& e, const QString& salt)
{
    const QString vin = textOf(e.vin, sizeof e.vin);
    return {
        {QStringLiteral("name"), textOf(e.name, sizeof e.name)},
        {QStringLiteral("ecu"),
         QStringLiteral("0x") + QString::number(e.rx, 16).toUpper()},
        {QStringLiteral("ecuName"), textOf(e.ecu_name, sizeof e.ecu_name)},
        {QStringLiteral("utc"), static_cast<qlonglong>(e.utc)},
        {QStringLiteral("vinKnown"), !vin.isEmpty()},
        {QStringLiteral("vinKey"), keyOf(salt, vin)},
        {QStringLiteral("fingerprint"),
         QString::fromLatin1(
             QByteArray(reinterpret_cast<const char*>(e.fingerprint),
                        sizeof e.fingerprint)
                 .toHex())},
        {QStringLiteral("sectors"), e.sectors},
        {QStringLiteral("sectorsWritten"), e.sectors_written},
        {QStringLiteral("nothingErased"),
         (e.flags & ECUIO_RECOVERY_NOTHING_ERASED) != 0},
        {QStringLiteral("restore"), (e.flags & ECUIO_RECOVERY_RESTORE) != 0},
        {QStringLiteral("attempts"), e.attempts},
    };
}

QVariantList unfinishedIn(const QByteArray& folder, const QString& salt)
{
    QVariantList rows;
    uint32_t count = 0;
    if (ecuio_journal_count(folder.constData(), &count, nullptr) != ECUIO_OK) {
        return rows;
    }
    for (uint32_t i = 0; i < count; ++i) {
        ecuio_journal_entry_t e{};
        e.struct_size = sizeof e;
        if (ecuio_journal_get(folder.constData(), i, &e) == ECUIO_OK &&
            e.state == ECUIO_JOURNAL_UNFINISHED) {
            rows.append(rowOf(e, salt));
        }
    }
    return rows;
}

}

void OperationFlow::refreshJournals()
{
    const QByteArray dir = folder().toUtf8();
    const QString salt = m_salt;
    QPointer<OperationFlow> self(this);
    const uint32_t asked = ++m_journalsAsked;
    m_journalPool.start([self, dir, salt, asked]() {
        const QVariantList rows = unfinishedIn(dir, salt);
        QCoreApplication* app = QCoreApplication::instance();
        if (app == nullptr) {
            return;
        }
        QMetaObject::invokeMethod(
            app,
            [self, rows, asked]() {
                if (self && self->m_journalsAsked == asked &&
                    self->m_journals != rows) {
                    self->m_journals = rows;
                    emit self->journalsChanged();
                }
            },
            Qt::QueuedConnection);
    });
}

void OperationFlow::exportJournal(const QString& name, const QUrl& to)
{
    const QByteArray dir = folder().toUtf8();
    const QString chosen = pathOfUrl(to);
    const QByteArray file = name.toUtf8();
    copyJob(QStringLiteral("journal"), [dir, chosen, file]() {
        if (chosen.isEmpty()) {
            return QVariantMap{
                {QStringLiteral("ok"), false},
                {QStringLiteral("name"), QString()},
                {QStringLiteral("words"),
                 QStringLiteral("Pick a folder on this device")}};
        }
        const QString into =
            QDir(chosen).filePath(QStringLiteral("bench-flash-package-") +
                                  QDateTime::currentDateTimeUtc().toString(
                                      QStringLiteral("yyyyMMdd-HHmmss")));
        const bool ok =
            ecuio_journal_export(dir.constData(), file.constData(),
                                 into.toUtf8().constData()) == ECUIO_OK;
        const char* why = ecuio_last_error_detail();
        return QVariantMap{
            {QStringLiteral("ok"), ok},
            {QStringLiteral("name"), QString()},
            {QStringLiteral("words"),
             ok ? QStringLiteral("Bench flash package saved")
                : QString::fromUtf8(
                      why != nullptr && *why != '\0' ? why : "Not exported")}};
    });
}
