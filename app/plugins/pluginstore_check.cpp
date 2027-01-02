#include "pluginstore.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <string>
#include <utility>
#include <vector>

#include "ecuio/plugin.h"
#include "ecuio/signals.h"
#include "operation/operation_lines.h"
#include "plugins/page_lines.h"
#include "plugins/plugin_lines.h"
#include "pluginstore_parts.h"

using namespace plugin_store;

namespace {

const QString kFixturesWords = QStringLiteral(
    "Value fixtures run from a plugin's folder with havne-cli plugins "
    "check: a packed plugin carries none");

QString text(const std::string& s)
{
    return QString::fromUtf8(s.data(), static_cast<qsizetype>(s.size()));
}

template <typename Write>
QJsonObject cliLine(size_t bytes, Write write)
{
    std::vector<char> buf(bytes);
    cli::Line line(buf.data(), buf.size());
    write(line);
    if (line.full()) {
        return {};
    }
    return QJsonDocument::fromJson(
               QByteArray(line.data(), static_cast<qsizetype>(line.size())))
        .object();
}

struct Uses {
    bool gauge = false;
    bool format2 = false;
    bool format4 = false;
};

std::string variantId(const ecuio_plugin_t* p, uint32_t v)
{
    char id[ECUIO_PLUGIN_VARIANT_ID_MAX + 1] = {};
    ecuio_plugin_variant(p, v, id, sizeof id);
    return id;
}

void readVariant(const ecuio_plugin_t* p, uint32_t v, Uses* uses,
                 QVariantList* variants, QVariantList* noGauge)
{
    const ecuio_signal_file_t* file = ecuio_plugin_variant_file(p, v);
    const ecuio_signal_set_t& set = *ecuio_plugin_variant_set(p, v);
    const std::string id = variantId(p, v);
    const uint32_t format = ecuio_signal_file_format(file);
    uses->format2 = uses->format2 || format >= 2;
    uses->format4 = uses->format4 || format >= 4;

    const ecuio_signal_source_t source = cli::source_of(file);
    const QString license = QString::fromUtf8(source.license);
    const bool shareAlike = (source.flags & ECUIO_SOURCE_SHARE_ALIKE) != 0;
    const QString words =
        shareAlike ? text(cli::share_alike_words(id.c_str(), source.license))
                   : QString();
    QString line =
        license.isEmpty()
            ? QStringLiteral("Variant '%1' states no license").arg(text(id))
            : QStringLiteral("Variant '%1' is under %2")
                  .arg(text(id), license);
    if (shareAlike) {
        line = words;
        line[0] = line[0].toUpper();
    }
    *variants << QVariantMap{{QStringLiteral("variant"), text(id)},
                             {QStringLiteral("license"), license},
                             {QStringLiteral("shareAlike"), shareAlike},
                             {QStringLiteral("words"), words},
                             {QStringLiteral("text"), line}};

    const std::vector<ecuio_signal_key_t> keys = cli::set_keys(&set, file);
    for (uint32_t i = 0; i < set.count; ++i) {
        const ecuio_signal_def_t& def = set.defs[i];
        const ecuio_signal_gauge_t* gauge = ecuio_signal_file_gauge(file, &def);
        uses->gauge =
            uses->gauge || (cli::own_signal(file, def) && gauge != nullptr);
        if (!cli::lacks_gauge(file, def, gauge)) {
            continue;
        }
        const char* key = i < keys.size() ? keys[i].text : nullptr;
        const QJsonObject o = cliLine(cli::no_gauge_line_bytes(), [&](auto& l) {
            cli::no_gauge_line(l, id.c_str(), def, key);
        });
        const QString name = QString::fromUtf8(def.name);
        const QString noGaugeWords = o.value(QStringLiteral("words")).toString();
        *noGauge << QVariantMap{
            {QStringLiteral("variant"), text(id)},
            {QStringLiteral("signal"), name},
            {QStringLiteral("key"), o.value(QStringLiteral("key")).toString()},
            {QStringLiteral("words"), noGaugeWords},
            {QStringLiteral("text"),
             QStringLiteral("%1 (%2): %3").arg(name, text(id), noGaugeWords)}};
    }
}

QVariantList failingPages(const ecuio_plugin_t* p, uint32_t pages,
                          uint32_t variants)
{
    QVariantList out;
    std::vector<std::pair<std::string, std::string>> seen;
    for (uint32_t i = 0; i < pages; ++i) {
        const cli::PageCheck c = cli::check_page(p, variants, i, &seen);
        if (c.words.empty()) {
            continue;
        }
        const QString name = text(c.name);
        out << QVariantMap{
            {QStringLiteral("file"), text(c.file)},
            {QStringLiteral("form"), text(c.form)},
            {QStringLiteral("name"), name},
            {QStringLiteral("words"), text(c.words)},
            {QStringLiteral("text"),
             QStringLiteral("%1 (%2%3): %4")
                 .arg(text(c.file), text(c.form),
                      name.isEmpty() ? QString()
                                     : QStringLiteral(", ") + name,
                      text(c.words))}};
    }
    return out;
}

QVariantList oldRequiresCore(const ecuio_plugin_t* p, const Uses& uses,
                             uint32_t pages)
{
    QVariantList out;
    uint16_t declared[3] = {};
    if (ecuio_plugin_requires_core(p, &declared[0], &declared[1],
                                   &declared[2]) != ECUIO_OK) {
        return out;
    }
    const auto add = [&](auto write) {
        const QJsonObject o = cliLine(1024, write);
        const QString words = o.value(QStringLiteral("warning")).toString();
        const QString declaredText =
            o.value(QStringLiteral("declared")).toString();
        const QString needs = o.value(QStringLiteral("needs")).toString();
        out << QVariantMap{
            {QStringLiteral("declared"), declaredText},
            {QStringLiteral("needs"), needs},
            {QStringLiteral("words"), words},
            {QStringLiteral("text"),
             QStringLiteral("requires core %1, and %2 is needed: %3")
                 .arg(declaredText, needs, words)}};
    };
    if (cli::gauge_needs_newer_core(declared, uses.gauge)) {
        add([&](auto& l) { cli::requires_core_line(l, declared); });
    }
    if (cli::format2_needs_newer_core(declared, uses.format2)) {
        add([&](auto& l) {
            cli::requires_core_line(l, declared, cli::kFormat2Core,
                                    "\"havne_signals\": 2");
        });
    }
    if (uses.format4 && cli::core_older_than(declared, cli::kFormat4Core)) {
        add([&](auto& l) {
            cli::requires_core_line(l, declared, cli::kFormat4Core,
                                    "\"havne_signals\": 4");
        });
    }
    if (cli::pages_need_newer_core(declared, pages)) {
        add([&](auto& l) { cli::pages_core_line(l, declared); });
    }
    return out;
}

QString conversationText(const ecuio_plugin_t* p)
{
    ecuio_plugin_conversation_t c{};
    c.struct_size = sizeof c;
    if (ecuio_plugin_conversation(p, &c) != ECUIO_OK) {
        return {};
    }
    QStringList ecus;
    for (uint32_t i = 0; i < c.ecu_count; ++i) {
        ecuio_plugin_conversation_ecu_t e{};
        e.struct_size = sizeof e;
        if (ecuio_plugin_conversation_ecu(p, i, &e) == ECUIO_OK) {
            ecus << QString::fromUtf8(e.id);
        }
    }
    return QStringLiteral(
               "Its conversation talks to %1 (%2 services, %3 security levels)")
        .arg(ecus.join(QStringLiteral(", ")))
        .arg(c.service_count)
        .arg(c.level_count);
}

QStringList planTexts(const ecuio_plugin_t* p, uint32_t ecus)
{
    QStringList out;
    uint32_t plans = 0;
    ecuio_plugin_operation_count(p, &plans);
    for (uint32_t i = 0; i < plans; ++i) {
        ecuio_plugin_operation_t o{};
        o.struct_size = sizeof o;
        if (ecuio_plugin_operation(p, i, &o) != ECUIO_OK) {
            continue;
        }
        const ecuio_plugin_conversation_ecu_t e =
            cli::conversation_ecu_at(p, ecus, o.rx_id);
        out << QStringLiteral("Plan %1, \"%2\": a %3 of class %4 on %5")
                   .arg(QString::fromUtf8(o.id), QString::fromUtf8(o.title),
                        QString::fromUtf8(cli::operation_kind_word(o.kind)),
                        QString::fromUtf8(cli::operation_class_word(o.op_class)),
                        QString::fromUtf8(e.id));
    }
    return out;
}

}

QVariantMap PluginStore::check(const QString& sha)
{
    (void)all();
    const auto it = m_held.find(sha);
    if (it == m_held.end()) {
        return refusal(QStringLiteral("The store has no such plugin"));
    }
    const ecuio_plugin_t* p = it->second.plugin;
    ecuio_plugin_info_t info{};
    info.struct_size = sizeof info;
    if (ecuio_plugin_info(p, &info) != ECUIO_OK) {
        return refusal(QStringLiteral("The plugin can't be read back"));
    }
    Uses uses;
    QVariantList variants;
    QVariantList noGauge;
    for (uint32_t v = 0; v < info.variant_count; ++v) {
        readVariant(p, v, &uses, &variants, &noGauge);
    }
    const QVariantList pages =
        failingPages(p, info.page_count, info.variant_count);
    const QVariantList core = oldRequiresCore(p, uses, info.page_count);
    ecuio_plugin_conversation_t c{};
    c.struct_size = sizeof c;
    const uint32_t ecus =
        ecuio_plugin_conversation(p, &c) == ECUIO_OK ? c.ecu_count : 0;
    return {{QStringLiteral("ok"), true},
            {QStringLiteral("words"), QString()},
            {QStringLiteral("nothingToFix"),
             pages.isEmpty() && core.isEmpty() && noGauge.isEmpty()},
            {QStringLiteral("pageCount"), static_cast<int>(info.page_count)},
            {QStringLiteral("pages"), pages},
            {QStringLiteral("requiresCore"), core},
            {QStringLiteral("noGauge"), noGauge},
            {QStringLiteral("variants"), variants},
            {QStringLiteral("conversation"), conversationText(p)},
            {QStringLiteral("plans"), planTexts(p, ecus)},
            {QStringLiteral("fixtures"), kFixturesWords}};
}
