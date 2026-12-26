// File/layer: app/signals/signalfilter.h | Qt Core, app layer, C++17
// Testing: BRIDGE: BridgeTest (test_bridge); QML: QmlTest (test_qml)

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <map>
#include <set>

// Finding a signal among many (ADR-0050): one rule and its state, for
// Live's list (LiveSignalModel holds one) and the Recordings page's
// signal rows (the page makes its own), so both filter alike. A row
// shows when every word typed is in its name or its unit, ignoring
// case; when it's plotted, if plottedOnly; when the session asks it, if
// askedOnly (Live's alone: a recording asks nothing); and when its group
// is chosen, or none is. QtCore only: test_bridge compiles it.
class SignalFilter : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed)
    Q_PROPERTY(
        bool plottedOnly READ plottedOnly WRITE setPlottedOnly NOTIFY changed)
    Q_PROPERTY(bool askedOnly READ askedOnly WRITE setAskedOnly NOTIFY changed)
    // The chosen groups' codes (ECUIO_SIGNAL_GROUP_*), in code order
    Q_PROPERTY(QVariantList groups READ groups NOTIFY changed)
    Q_PROPERTY(QVariantList modules READ modules NOTIFY changed)
    // Anything narrows the list
    Q_PROPERTY(bool active READ active NOTIFY changed)

public:
    explicit SignalFilter(QObject* parent = nullptr);

    QString text() const { return m_text; }
    void setText(const QString& text);
    bool plottedOnly() const { return m_plottedOnly; }
    void setPlottedOnly(bool on);
    bool askedOnly() const { return m_askedOnly; }
    void setAskedOnly(bool on);
    QVariantList groups() const;
    QVariantList modules() const;
    bool active() const;

    // asked: the session asks the row (the default pick's "not asked"
    // rows aren't)
    // A row with no module (-1) passes only while no module is chosen
    Q_INVOKABLE bool matches(const QString& name, const QString& unit,
                             int group, bool plotted, bool asked = true,
                             int module = -1,
                             const QString& label = QString()) const;
    Q_INVOKABLE bool chosen(int group) const;
    Q_INVOKABLE void toggleGroup(int group);
    Q_INVOKABLE void toggleModule(int module);
    void keepModules(const QVariantList& choices);
    Q_INVOKABLE void clear();
    // A choice for each group among codes: {code, name} in code order,
    // each once, a code core doesn't know counted as Other
    Q_INVOKABLE QVariantList groupChoices(const QVariantList& codes) const;
    // rows: [{ module, moduleName }]; gives [{ index, name }] in module order
    Q_INVOKABLE QVariantList moduleChoices(const QVariantList& rows) const;

    // A code core doesn't name is Other's (ADR-0050)
    static int known(int group);
    static QString groupName(int group);

signals:
    void changed();

private:
    QString m_text;
    QStringList m_words; // the text's words, case-folded
    bool m_plottedOnly = false;
    bool m_askedOnly = false;
    std::set<int> m_groups;
    std::set<int> m_modules;
    std::map<int, QString> m_moduleNameAtIndex;
};
