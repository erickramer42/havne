#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "ecuio/core.h"
#include "ecuio/operation.h"
#include "ecuio/plugin.h"

#include <atomic>
#include <functional>
#include <memory>

class OperationFlow : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList plans READ plans NOTIFY plansChanged)
    Q_PROPERTY(QVariantMap plugin READ plugin NOTIFY plansChanged)
    Q_PROPERTY(QVariantMap state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool running READ running NOTIFY stateChanged)
    Q_PROPERTY(bool writing READ writing NOTIFY stateChanged)
    Q_PROPERTY(QVariantList held READ held NOTIFY heldChanged)
    Q_PROPERTY(QVariantList candidates READ candidates NOTIFY candidatesChanged)
    Q_PROPERTY(QVariantList journals READ journals NOTIFY journalsChanged)
    Q_PROPERTY(QString vinSalt READ vinSalt WRITE setVinSalt NOTIFY
                   candidatesChanged)
    Q_PROPERTY(QVariantList copies READ copies NOTIFY copiesChanged)

public:
    using Job = std::function<QVariantMap()>;
    using Done = std::function<void(const QVariantMap&)>;
    using Post = std::function<void(Job, Done)>;

    static constexpr int StartWaitMs = 60000;

    explicit OperationFlow(QObject* parent = nullptr);

    static QString folder();
    void setPost(Post post) { m_post = std::move(post); }
    void setLog(std::function<void(const QString&)> log)
    {
        m_log = std::move(log);
    }

    void begin(ecuio_session_t* session, const ecuio_plugin_t* plugin,
               uint32_t channels, const QStringList& choose = {});
    void poll();
    void end();

    QVariantList plans() const { return m_plans; }
    QVariantMap plugin() const { return m_pluginRow; }
    QVariantMap state() const { return m_state; }
    bool running() const { return m_running || m_starting; }
    bool writing() const;
    QVariantList held() const { return m_held; }
    QVariantList candidates() const { return m_candidates; }
    QVariantList journals() const { return m_journals; }
    QString vinSalt() const { return m_salt; }
    void setVinSalt(const QString& salt);
    QVariantList copies() const { return m_copies; }

    Q_INVOKABLE QVariantList confirmFor(int index, const QString& kind) const;
    Q_INVOKABLE QVariantMap start(const QVariantMap& ask);
    Q_INVOKABLE QVariantMap cancel();
    // trap: acts, not a query: cancels a run before its first erase (false)
    Q_INVOKABLE bool stopForClose();
    // trap: a session end's query: stopForClose for a flash, restore or recovery alone, its start included; a copy or another read runs on (false)
    bool stopForEndQuery();
    Q_INVOKABLE void refreshCopies();
    Q_INVOKABLE void refreshJournals();
    Q_INVOKABLE void exportJournal(const QString& name, const QUrl& to);
    Q_INVOKABLE void verifyCopy(const QString& name);
    Q_INVOKABLE void hashFile(const QString& path);
    Q_INVOKABLE void exportCopy(const QString& name, const QUrl& to);
    Q_INVOKABLE void importCopy(const QUrl& from);
    Q_INVOKABLE void removeCopy(const QString& name);
    Q_INVOKABLE QString localPathOf(const QUrl& url) const;

    Qt::HANDLE startThreadForTesting() const { return m_startThread.load(); }
    const ecuio_session_t* sessionForTesting() const { return m_session; }
    uint32_t startFlagsForTesting() const { return m_startFlags.load(); }
    int startCandidateForTesting() const
    {
        return m_startCandidate.load();
    }

signals:
    void plansChanged();
    void stateChanged();
    void heldChanged();
    void candidatesChanged();
    void journalsChanged();
    void copiesChanged();
    void started(bool ok, const QString& words);
    void ended(const QString& end, const QString& words);
    void copyAnswered(const QString& what, const QString& name, bool ok,
                      const QString& words);

private:
    void launch(const QVariantMap& ask, uint32_t session);
    void answered(const QVariantMap& ask, uint32_t session,
                  const QVariantMap& r);
    void readPlans();
    void readHeld();
    void readCandidates();
    void logCodes();
    void finish();
    void log(const QString& line);
    void copyJob(const QString& what, const std::function<QVariantMap()>& job);

    ecuio_session_t* m_session = nullptr;
    const ecuio_plugin_t* m_plugin = nullptr;
    uint32_t m_channels = 0;
    uint32_t m_sessions = 0;
    std::shared_ptr<std::atomic<uint32_t>> m_live =
        std::make_shared<std::atomic<uint32_t>>(0);
    std::shared_ptr<std::atomic<bool>> m_startStop =
        std::make_shared<std::atomic<bool>>(false);
    uint32_t m_copiesAsked = 0;
    uint32_t m_warned = 0;
    Post m_post;
    std::function<void(const QString&)> m_log;
    QVariantList m_plans;
    QVariantMap m_pluginRow;
    QStringList m_choose;
    QVariantMap m_state;
    QVariantList m_held;
    QVariantList m_candidates;
    QVariantList m_journals;
    uint32_t m_journalsAsked = 0;
    QString m_salt;
    QVariantList m_copies;
    ecuio_operation_state_t m_last{};
    QString m_plan;
    QElapsedTimer m_since;
    bool m_running = false;
    bool m_starting = false;
    bool m_cancelAsked = false;
    bool m_flash = false;
    std::atomic<Qt::HANDLE> m_startThread{nullptr};
    std::atomic<uint32_t> m_startFlags{0};
    std::atomic<int> m_startCandidate{-1};
    // One job at a time: a listing holds each copy open, which fails a remove
    QThreadPool m_copyPool;
    QThreadPool m_journalPool;
};
