#include "sessionendguard.h"

#include <QByteArray>
#include <QSessionManager>
#include <QWindow>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

SessionEndGuard::SessionEndGuard(std::function<bool()> writing,
                                 QWindow* window, QObject* parent)
    : QObject(parent), m_writing(std::move(writing)), m_window(window)
{
}

SessionEndGuard::~SessionEndGuard()
{
    setBlock(false);
}

QString SessionEndGuard::reasonWords()
{
    return tr("Havne is writing to a module. Stopping now would leave it "
              "half written.");
}

void SessionEndGuard::refresh()
{
    setBlock(m_writing && m_writing());
}

void SessionEndGuard::commitData(QSessionManager& manager)
{
    if (m_writing && m_writing()) {
        // trap: XSMP honors cancel() only once interaction is granted
        (void)manager.allowsInteraction();
        manager.cancel();
    }
}

bool SessionEndGuard::nativeEventFilter(const QByteArray& type, void* message,
                                        qintptr* result)
{
#ifdef Q_OS_WIN
    if (type == "windows_generic_MSG" && message != nullptr && result != nullptr &&
        m_writing && m_writing()) {
        const auto* msg = static_cast<const MSG*>(message);
        if (msg->message == WM_QUERYENDSESSION) {
            *result = 0;
            return true;
        }
    }
#else
    (void)type;
    (void)message;
    (void)result;
#endif
    return false;
}

void SessionEndGuard::setBlock(bool on)
{
    if (on == m_refusing) {
        return;
    }
    m_refusing = on;
#ifdef Q_OS_WIN
    if (m_window != nullptr) {
        // NOLINTNEXTLINE(performance-no-int-to-ptr)
        const auto hwnd = reinterpret_cast<HWND>(m_window->winId());
        if (on) {
            const QString words = reasonWords();
            (void)ShutdownBlockReasonCreate(
                hwnd, reinterpret_cast<LPCWSTR>(words.utf16()));
        } else {
            (void)ShutdownBlockReasonDestroy(hwnd);
        }
    }
#endif
}
