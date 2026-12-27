#include "operationflow.h"

#include "bridge/corewords.h"
#include "ecuio/dump.h"
#include "platform/urlwrite.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QTemporaryDir>

namespace {

struct CopyAnswer {
    bool ok = false;
    QString words;
    QString name;
};

QVariantMap mapOf(const CopyAnswer& a)
{
    return {{QStringLiteral("ok"), a.ok},
            {QStringLiteral("words"), a.words},
            {QStringLiteral("name"), a.name}};
}

QByteArray pathIn(const QString& name)
{
    return QDir(OperationFlow::folder()).filePath(name).toUtf8();
}

CopyAnswer verifyAt(const QByteArray& path)
{
    CopyAnswer a;
    ecuio_dump_t* d = nullptr;
    if (ecuio_dump_open(path.constData(), &d) != ECUIO_OK) {
        a.words = detailOr(QStringLiteral("The copy can't be opened"));
        return a;
    }
    char given[ECUIO_DUMP_NAME_MAX] = {};
    a.ok =
        ecuio_dump_verify(d, nullptr, nullptr, given, sizeof given) == ECUIO_OK;
    a.words = a.ok ? QStringLiteral("Sound: its image, its record and its "
                                    "name all check")
                   : detailOr(QStringLiteral("The copy is damaged"));
    ecuio_dump_info_t info{};
    info.struct_size = sizeof info;
    if (a.ok && ecuio_dump_get_info(d, &info) == ECUIO_OK) {
        const QByteArray image(
            reinterpret_cast<const char*>(info.image_sha256), 32);
        a.words += QStringLiteral(". Image %1")
                       .arg(QString::fromLatin1(image.toHex()));
    }
    a.name = QString::fromUtf8(given);
    ecuio_dump_close(d);
    return a;
}

CopyAnswer exportAt(const QByteArray& path, const QUrl& to)
{
    CopyAnswer a;
    QTemporaryDir scratch;
    ecuio_dump_t* d = nullptr;
    if (!scratch.isValid()) {
        a.words = QStringLiteral("No scratch folder to export through");
        return a;
    }
    if (ecuio_dump_open(path.constData(), &d) != ECUIO_OK) {
        a.words = detailOr(QStringLiteral("The copy can't be opened"));
        return a;
    }
    const bool made = ecuio_dump_export(d, ECUIO_DUMP_EXPORT_RESTORE,
                                        scratch.path().toUtf8().constData(),
                                        nullptr, nullptr, nullptr) == ECUIO_OK;
    a.words =
        made ? QString() : detailOr(QStringLiteral("The copy wasn't exported"));
    ecuio_dump_close(d);
    if (!made) {
        return a;
    }
    const QStringList files = QDir(scratch.path()).entryList(QDir::Files);
    QFile f(QDir(scratch.path()).filePath(files.value(0)));
    if (files.size() != 1 || !f.open(QIODevice::ReadOnly)) {
        a.words = QStringLiteral("The exported copy can't be read back");
        return a;
    }
    a.name = files.first();
    a.ok = writeToUrl(to, f.readAll());
    a.words = a.ok ? QStringLiteral("Exported")
                   : QStringLiteral("The copy couldn't be written there");
    return a;
}

CopyAnswer importFrom(const QUrl& from)
{
    CopyAnswer a;
    QTemporaryDir scratch;
    QString path = pathOfUrl(from);
    if (!from.isLocalFile()) {
        QFile in;
        QFile out(scratch.filePath(QStringLiteral("picked.havnedump")));
        if (!scratch.isValid() || !openPicked(in, path, QIODevice::ReadOnly) ||
            !out.open(QIODevice::WriteOnly) || out.write(in.readAll()) < 0 ||
            !out.flush()) {
            a.words = QStringLiteral("The file can't be read");
            return a;
        }
        path = out.fileName();
    }
    const QString dir = OperationFlow::folder();
    QDir().mkpath(dir);
    char given[ECUIO_DUMP_NAME_MAX] = {};
    a.ok =
        ecuio_dump_import(path.toUtf8().constData(), dir.toUtf8().constData(),
                          given, sizeof given) == ECUIO_OK;
    a.name = QString::fromUtf8(given);
    a.words = a.ok ? QStringLiteral("Imported")
                   : detailOr(QStringLiteral("Not imported"));
    return a;
}

} // namespace

void OperationFlow::copyJob(const QString& what,
                            const std::function<QVariantMap()>& job)
{
    QPointer<OperationFlow> self(this);
    m_copyPool.start([self, what, job]() {
        const QVariantMap r = job();
        QCoreApplication* app = QCoreApplication::instance();
        if (app == nullptr) {
            return;
        }
        QMetaObject::invokeMethod(
            app,
            [self, what, r]() {
                if (self) {
                    emit self->copyAnswered(
                        what, r.value(QStringLiteral("name")).toString(),
                        r.value(QStringLiteral("ok")).toBool(),
                        r.value(QStringLiteral("words")).toString());
                    self->refreshCopies();
                }
            },
            Qt::QueuedConnection);
    });
}

void OperationFlow::verifyCopy(const QString& name)
{
    const QByteArray path = pathIn(name);
    copyJob(QStringLiteral("verify"), [path, name]() {
        CopyAnswer a = verifyAt(path);
        a.name = name;
        return mapOf(a);
    });
}

void OperationFlow::exportCopy(const QString& name, const QUrl& to)
{
    const QByteArray path = pathIn(name);
    copyJob(QStringLiteral("export"),
            [path, to]() { return mapOf(exportAt(path, to)); });
}

void OperationFlow::importCopy(const QUrl& from)
{
    copyJob(QStringLiteral("import"),
            [from]() { return mapOf(importFrom(from)); });
}

void OperationFlow::hashFile(const QString& path)
{
    copyJob(QStringLiteral("hash"), [path]() {
        CopyAnswer a;
        a.name = path;
        QFile f(path);
        QCryptographicHash h(QCryptographicHash::Sha256);
        a.ok = f.open(QIODevice::ReadOnly) && h.addData(&f);
        a.words = a.ok ? QString::fromLatin1(h.result().toHex())
                       : QStringLiteral("The file can't be read");
        return mapOf(a);
    });
}

void OperationFlow::removeCopy(const QString& name)
{
    const QByteArray dir = folder().toUtf8();
    const QByteArray file = name.toUtf8();
    copyJob(QStringLiteral("remove"), [dir, file, name]() {
        CopyAnswer a;
        a.name = name;
        a.ok = ecuio_dump_remove(dir.constData(), file.constData()) == ECUIO_OK;
        a.words = a.ok ? QStringLiteral("Removed")
                       : detailOr(QStringLiteral("Not removed"));
        return mapOf(a);
    });
}

QString OperationFlow::localPathOf(const QUrl& url) const
{
    return pathOfUrl(url);
}
