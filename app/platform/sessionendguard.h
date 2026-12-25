#pragma once

#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QString>

#include <functional>

class QSessionManager;
class QWindow;

class SessionEndGuard : public QObject, public QAbstractNativeEventFilter
{
    Q_OBJECT
public:
    SessionEndGuard(std::function<bool()> writing, QWindow* window,
                    QObject* parent = nullptr);
    ~SessionEndGuard() override;

    static QString reasonWords();

    bool refusing() const { return m_refusing; }

    bool nativeEventFilter(const QByteArray& type, void* message,
                           qintptr* result) override;

public slots:
    void refresh();
    void commitData(QSessionManager& manager);

private:
    void setBlock(bool on);

    std::function<bool()> m_writing;
    QWindow* m_window;
    bool m_refusing = false;
};
