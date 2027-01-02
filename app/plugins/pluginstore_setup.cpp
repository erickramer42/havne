#include "pluginstore.h"

#include <QJsonObject>

#include "pluginstore_parts.h"

using namespace plugin_store;

QVariantMap PluginStore::named(const QByteArray& bytes)
{
    Named named;
    QString words;
    if (!nameOf(bytes, &named, &words)) {
        return refusal(words);
    }
    return {{QStringLiteral("ok"), true},
            {QStringLiteral("words"), QString()},
            {QStringLiteral("id"), named.id},
            {QStringLiteral("name"), named.name},
            {QStringLiteral("version"), named.version}};
}

QJsonObject PluginStore::factsOf(const QString& sha)
{
    (void)all();
    const auto it = m_held.find(sha);
    if (it == m_held.end()) {
        return {};
    }
    const QJsonObject f = facts(it->second.id);
    QJsonObject out{{kMine, f.value(kMine).toBool()}};
    const QString importedFor = f.value(kImportedFor).toString();
    if (!importedFor.isEmpty()) {
        out.insert(kImportedFor, importedFor);
    }
    const QJsonObject from = f.value(kWrappedFrom).toObject();
    if (!from.isEmpty()) {
        out.insert(kWrappedFrom, from);
    }
    return out;
}

QVariantMap PluginStore::takeFacts(const QString& sha, const QJsonObject& given)
{
    (void)all();
    const auto it = m_held.find(sha);
    if (it == m_held.end()) {
        return refusal(QStringLiteral("The store has no such plugin"));
    }
    const QStringList variants = it->second.variants;
    bool changed = false;
    const bool saved = changeFacts(it->second.id, [&](QJsonObject& f) {
        if (given.value(kMine).toBool() && !f.value(kMine).toBool()) {
            f.insert(kMine, true);
            changed = true;
        }
        const QString vehicle = given.value(kImportedFor).toString();
        if (!vehicle.isEmpty() && !f.contains(kImportedFor)) {
            f.insert(kImportedFor, vehicle);
            changed = true;
        }
        QJsonObject from = f.value(kWrappedFrom).toObject();
        const QJsonObject more = given.value(kWrappedFrom).toObject();
        for (auto m = more.begin(); m != more.end(); ++m) {
            const QString variant = m.value().toString();
            if (variants.contains(variant) && !from.contains(m.key())) {
                from.insert(m.key(), variant);
                changed = true;
            }
        }
        if (!from.isEmpty()) {
            f.insert(kWrappedFrom, from);
        }
    });
    return {{QStringLiteral("ok"), true},
            {QStringLiteral("words"),
             saved || !changed
                 ? QString()
                 : QStringLiteral("Its facts are kept, but the store's index "
                                  "couldn't be written yet: if no later "
                                  "change writes it before the app closes, "
                                  "after a restart they are gone")}};
}
