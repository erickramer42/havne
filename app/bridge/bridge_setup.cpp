#include "sessionbridge.h"
#include "healthreport.h"
#include "platform/urlwrite.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStringList>

namespace {

using SetupPlugin = BridgeState::SetupPlugin;

const QString kFormatKey = QStringLiteral("havne_setup");
constexpr int kSetupFormat = 1;
const QString kPackage = QStringLiteral("package");
const QString kSha = QStringLiteral("sha256");
const QStringList kTopKeys{QStringLiteral("havne_setup"),
                           QStringLiteral("identifies"),
                           QStringLiteral("dashboards"),
                           QStringLiteral("vehicles"),
                           QStringLiteral("plugins")};
const QStringList kPluginKeys{kSha, kPackage, QStringLiteral("mine"),
                              QStringLiteral("importedFor"),
                              QStringLiteral("wrappedFrom")};
const QStringList kForms{QStringLiteral("phone"), QStringLiteral("desktop")};
// trap: VehicleBook.qml's bookKeys and entryKeys, the keys the book knows
const QStringList kBookKeys{
    QStringLiteral("format"), QStringLiteral("salt"),
    QStringLiteral("picked"), QStringLiteral("list"),
    QStringLiteral("unmigrated"), QStringLiteral("migrated")};
const QStringList kEntryKeys{
    QStringLiteral("id"),         QStringLiteral("label"),
    QStringLiteral("vinKey"),     QStringLiteral("uri"),
    QStringLiteral("plotted"),    QStringLiteral("unplotted"),
    QStringLiteral("picks"),      QStringLiteral("own"),
    QStringLiteral("vinMatches"), QStringLiteral("baseline"),
    QStringLiteral("unmigrated"), QStringLiteral("migrated"),
    QStringLiteral("besideNote"), QStringLiteral("talker")};

QVariantMap refused(const QString& words)
{
    return {{QStringLiteral("ok"), false}, {QStringLiteral("words"), words}};
}

QString unknownKey(const QJsonObject& o, const QStringList& known)
{
    for (auto it = o.begin(); it != o.end(); ++it) {
        if (!known.contains(it.key())) {
            return it.key();
        }
    }
    return {};
}

QString unknownWords(const QString& key, const QString& where)
{
    return QStringLiteral("The file holds a key this version doesn't know, "
                          "%1, in %2")
        .arg(key, where);
}

QByteArray valueText(const QJsonValue& value)
{
    if (value.isObject()) {
        return QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
    }
    if (value.isArray()) {
        return QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact);
    }
    const QByteArray one =
        QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
    return one.mid(1, one.size() - 2);
}

QString bookProblem(const QJsonValue& value)
{
    if (value.isUndefined()) {
        return {};
    }
    if (!value.isObject()) {
        return QStringLiteral("The file's vehicles aren't a vehicle book");
    }
    const QJsonObject book = value.toObject();
    const QString key = unknownKey(book, kBookKeys);
    if (!key.isEmpty()) {
        return unknownWords(key, QStringLiteral("the vehicle book"));
    }
    if (!book.value(QStringLiteral("list")).isUndefined() &&
        !book.value(QStringLiteral("list")).isArray()) {
        return QStringLiteral("The file's vehicles aren't a vehicle book");
    }
    const QJsonArray list = book.value(QStringLiteral("list")).toArray();
    for (qsizetype i = 0; i < list.size(); ++i) {
        if (!list.at(i).isObject()) {
            return QStringLiteral("Vehicle %1 in the file isn't an object")
                .arg(i + 1);
        }
        const QString inner = unknownKey(list.at(i).toObject(), kEntryKeys);
        if (!inner.isEmpty()) {
            return unknownWords(inner,
                                QStringLiteral("vehicle %1").arg(i + 1));
        }
    }
    return {};
}

QString dashboardsProblem(const QJsonValue& value)
{
    if (value.isUndefined()) {
        return {};
    }
    if (!value.isObject()) {
        return QStringLiteral("The file's dashboards aren't one layout a form");
    }
    const QJsonObject forms = value.toObject();
    const QString key = unknownKey(forms, kForms);
    if (!key.isEmpty()) {
        return unknownWords(key, QStringLiteral("the dashboards"));
    }
    for (auto it = forms.begin(); it != forms.end(); ++it) {
        if (!it.value().isObject()) {
            return QStringLiteral("The file's %1 layout isn't an object")
                .arg(it.key());
        }
    }
    return {};
}

struct PluginRead {
    QVariantMap entry;
    QString problem;
};

PluginRead readPlugin(const QJsonValue& value, qsizetype at,
                      const QVariantList& store,
                      std::vector<SetupPlugin>* pending)
{
    const QString which = QStringLiteral("plugin %1").arg(at + 1);
    if (!value.isObject()) {
        return {{}, QStringLiteral("The file's %1 isn't an object").arg(which)};
    }
    const QJsonObject p = value.toObject();
    const QString key = unknownKey(p, kPluginKeys);
    if (!key.isEmpty()) {
        return {{}, unknownWords(key, which)};
    }
    const QString sha = p.value(kSha).toString();
    if (!p.value(kPackage).isString() || sha.isEmpty()) {
        return {{}, QStringLiteral("The file's %1 has no package or no "
                                   "SHA-256")
                        .arg(which)};
    }
    const QByteArray bytes = p.value(kPackage).toString().toUtf8();
    const QString hashed = QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    if (hashed != sha) {
        return {{}, QStringLiteral("The file's %1 doesn't hash to its SHA-256: "
                                   "the file was changed after it was saved")
                        .arg(which)};
    }
    QVariantMap facts;
    for (const QString& fact : {QStringLiteral("mine"),
                                QStringLiteral("importedFor"),
                                QStringLiteral("wrappedFrom")}) {
        if (p.contains(fact)) {
            facts.insert(fact, p.value(fact).toVariant());
        }
    }
    QVariantMap entry = PluginStore::named(bytes);
    entry.insert(kSha, sha);
    entry.insert(QStringLiteral("mine"), p.value(QStringLiteral("mine")).toBool());
    entry.insert(QStringLiteral("importedFor"),
                 p.value(QStringLiteral("importedFor")).toString());
    QString here;
    QString hereVersion;
    for (const QVariant& v : store) {
        const QVariantMap held = v.toMap();
        if (held.value(kSha).toString() == sha) {
            here = QStringLiteral("same");
            break;
        }
        if (held.value(QStringLiteral("ok")).toBool() &&
            held.value(QStringLiteral("id")) == entry.value(QStringLiteral("id"))) {
            here = held.value(QStringLiteral("mine")).toBool()
                       ? QStringLiteral("mine")
                       : QStringLiteral("other");
            hereVersion = held.value(QStringLiteral("version")).toString();
        }
    }
    entry.insert(QStringLiteral("here"), here);
    entry.insert(QStringLiteral("hereVersion"), hereVersion);
    pending->push_back({sha, bytes, facts});
    return {entry, {}};
}

QVariantMap readSetup(const QByteArray& bytes, const QVariantList& store,
                      std::vector<SetupPlugin>* pending)
{
    const QString notOne = QStringLiteral("The file isn't a setup file");
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        return refused(notOne);
    }
    const QJsonObject top = doc.object();
    const QJsonValue format = top.value(kFormatKey);
    if (!format.isDouble() || format.toDouble() < 1 ||
        format.toDouble() != static_cast<double>(format.toInt())) {
        return refused(notOne);
    }
    if (format.toInt() > kSetupFormat) {
        return refused(QStringLiteral("The file was made by a newer version of "
                                      "Havne (setup format %1)")
                           .arg(format.toInt()));
    }
    QString problem = unknownKey(top, kTopKeys);
    if (!problem.isEmpty()) {
        return refused(unknownWords(problem, QStringLiteral("the file")));
    }
    if (!top.value(QStringLiteral("identifies")).isUndefined() &&
        !top.value(QStringLiteral("identifies")).isBool()) {
        return refused(notOne);
    }
    problem = bookProblem(top.value(QStringLiteral("vehicles")));
    if (problem.isEmpty()) {
        problem = dashboardsProblem(top.value(QStringLiteral("dashboards")));
    }
    if (problem.isEmpty() && !top.value(QStringLiteral("plugins")).isUndefined() &&
        !top.value(QStringLiteral("plugins")).isArray()) {
        problem = QStringLiteral("The file's plugins aren't a list");
    }
    if (!problem.isEmpty()) {
        return refused(problem);
    }
    std::vector<SetupPlugin> held;
    QVariantList plugins;
    QSet<QString> ids;
    const QJsonArray list = top.value(QStringLiteral("plugins")).toArray();
    for (qsizetype i = 0; i < list.size(); ++i) {
        const PluginRead read = readPlugin(list.at(i), i, store, &held);
        if (!read.problem.isEmpty()) {
            return refused(read.problem);
        }
        const QString id = read.entry.value(QStringLiteral("id")).toString();
        if (!id.isEmpty() && ids.contains(id)) {
            return refused(QStringLiteral("The file holds two plugins with the "
                                          "id %1: it can't say which one a "
                                          "vehicle picks")
                               .arg(id));
        }
        ids.insert(id);
        plugins.append(read.entry);
    }
    *pending = std::move(held);
    return {{QStringLiteral("ok"), true},
            {QStringLiteral("words"), QString()},
            {QStringLiteral("identifies"),
             top.value(QStringLiteral("identifies")).toBool()},
            {QStringLiteral("dashboards"),
             top.value(QStringLiteral("dashboards")).toObject().toVariantMap()},
            {QStringLiteral("vehicles"),
             top.value(QStringLiteral("vehicles")).toObject().toVariantMap()},
            {QStringLiteral("plugins"), plugins}};
}

QString importedLine(const QVariantMap& r)
{
    return r.value(QStringLiteral("ok")).toBool()
               ? QStringLiteral("Setup: plugin %1 %2 (%3)")
                     .arg(r.value(QStringLiteral("name")).toString(),
                          r.value(QStringLiteral("version")).toString(),
                          r.value(QStringLiteral("here")).toString() ==
                                  QLatin1String("same")
                              ? QStringLiteral("already here")
                              : QStringLiteral("restored"))
               : QStringLiteral("Setup: plugin not restored: %1")
                     .arg(r.value(QStringLiteral("words")).toString());
}

}

QVariantMap SessionBridge::saveSetupFile(const QString& head, const QUrl& url)
{
    const bool removable = pickedDocumentRemovable(url);
    QString words;
    QByteArray bytes;
    QJsonParseError error{};
    const QJsonDocument given = QJsonDocument::fromJson(head.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !given.isObject()) {
        words = QStringLiteral("There is no setup to save");
    }
    QJsonArray plugins;
    int unloaded = 0;
    for (const QVariant& v : m_pluginStore.all()) {
        const QVariantMap e = v.toMap();
        if (!words.isEmpty()) {
            break;
        }
        if (!e.value(QStringLiteral("ok")).toBool()) {
            ++unloaded;
            continue;
        }
        const QString sha = e.value(kSha).toString();
        const QString name = e.value(QStringLiteral("name")).toString();
        QString why;
        const QByteArray package = m_pluginStore.packed(sha, &why);
        const QString text = QString::fromUtf8(package);
        if (package.isEmpty()) {
            words = QStringLiteral("%1: %2").arg(name, why);
        } else if (text.toUtf8() != package) {
            words = QStringLiteral("%1's copy isn't UTF-8 text").arg(name);
        } else {
            QJsonObject p = m_pluginStore.factsOf(sha);
            p.insert(kSha, sha);
            p.insert(kPackage, text);
            plugins.append(p);
        }
    }
    if (words.isEmpty()) {
        const QJsonObject parts = given.object();
        bytes = "{\"havne_setup\":" + QByteArray::number(kSetupFormat);
        for (const QString& key : {QStringLiteral("identifies"),
                                   QStringLiteral("dashboards"),
                                   QStringLiteral("vehicles")}) {
            const QJsonValue value = parts.value(key);
            if (!value.isUndefined()) {
                bytes += ",\"" + key.toUtf8() + "\":" + valueText(value);
            }
        }
        bytes += ",\"plugins\":" + valueText(plugins) + "}\n";
        if (bytes.size() > setupFileMaxBytes) {
            bytes.clear();
            words = QStringLiteral("The setup is over %1 MiB, a setup file's "
                                   "most")
                        .arg(setupFileMaxBytes / (1024 * 1024));
        }
    }
    const bool written =
        savePickedDocument(url, bytes, words.isEmpty(), removable, &words);
    emit logMessage(written ? QStringLiteral("Setup saved to a file (%1 "
                                             "plugins, %2 bytes)")
                                  .arg(plugins.size())
                                  .arg(bytes.size())
                            : QStringLiteral("Setup not saved: %1").arg(words));
    return {{QStringLiteral("ok"), written},
            {QStringLiteral("words"), written ? QString() : words},
            {QStringLiteral("plugins"), static_cast<int>(plugins.size())},
            {QStringLiteral("unloaded"), unloaded}};
}

QVariantMap SessionBridge::readSetupFile(const QUrl& url)
{
    dropSetup();
    QFile file;
    QByteArray bytes;
    if (openPicked(file, pathOfUrl(url), QIODevice::ReadOnly)) {
        bytes = file.read(setupFileMaxBytes + 1);
    }
    QVariantMap result;
    if (!file.isOpen()) {
        result = refused(QStringLiteral("Couldn't read the file"));
    } else if (bytes.size() > setupFileMaxBytes) {
        result = refused(QStringLiteral("The file is over %1 MiB, a setup "
                                        "file's most")
                             .arg(setupFileMaxBytes / (1024 * 1024)));
    } else {
        if (bytes.startsWith("\xEF\xBB\xBF")) {
            bytes.remove(0, 3);
        }
        result = readSetup(bytes, m_pluginStore.all(), &m_setupPending);
    }
    emit logMessage(
        result.value(QStringLiteral("ok")).toBool()
            ? QStringLiteral("Setup file read (%1 plugins): nothing is kept "
                             "until its review is confirmed")
                  .arg(result.value(QStringLiteral("plugins")).toList().size())
            : QStringLiteral("Setup file not read: %1")
                  .arg(result.value(QStringLiteral("words")).toString()));
    return result;
}

QVariantMap SessionBridge::restoreSetupPlugins(const QVariantMap& vehicleIds)
{
    if (connected() || connecting()) {
        return refused(QStringLiteral("Disconnect first: a setup file isn't "
                                      "restored while a session is connected"));
    }
    (void)m_pluginStore.all();
    const std::vector<SetupPlugin> held = std::move(m_setupPending);
    m_setupPending.clear();
    QVariantList out;
    for (const SetupPlugin& p : held) {
        const bool here = !m_pluginStore.factsOf(p.sha).isEmpty();
        QVariantMap r = m_pluginStore.import(p.bytes);
        r.insert(QStringLiteral("here"),
                 here ? QStringLiteral("same") : QString());
        if (r.value(QStringLiteral("ok")).toBool() && !here) {
            QJsonObject given = QJsonObject::fromVariantMap(p.facts);
            const QString vehicle =
                vehicleIds.value(given.value(QStringLiteral("importedFor"))
                                     .toString())
                    .toString();
            given.remove(QStringLiteral("importedFor"));
            if (!vehicle.isEmpty()) {
                given.insert(QStringLiteral("importedFor"), vehicle);
            }
            const QString said =
                m_pluginStore.takeFacts(p.sha, given)
                    .value(QStringLiteral("words"))
                    .toString();
            if (!said.isEmpty()) {
                r.insert(QStringLiteral("words"), said);
            }
        }
        r.insert(kSha, p.sha);
        emit logMessage(importedLine(r));
        out.append(r);
    }
    return {{QStringLiteral("ok"), true},
            {QStringLiteral("words"), QString()},
            {QStringLiteral("plugins"), out}};
}
