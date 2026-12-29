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
                                 std::function<bool()> stopOrHeld,
                                 QWindow* window, QObject* parent)
    : QObject(parent), m_writing(std::move(writing)),
      m_stopOrHeld(std::move(stopOrHeld)), m_window(window)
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

// trap: stopOrHeld is core's one step for a flash, restore or recovery (cancel before the first erase, refuse past it), so no erase starts after an end was allowed; a copy or another read is left running
bool SessionEndGuard::asked()
{
    const bool held = m_stopOrHeld ? m_stopOrHeld() : (m_writing && m_writing());
    if (held) {
        setBlock(true);
    }
    return held;
}

void SessionEndGuard::commitData(QSessionManager& manager)
{
    if (asked()) {
        // trap: XSMP honors cancel() only once interaction is granted
        (void)manager.allowsInteraction();
        manager.cancel();
    }
}

bool SessionEndGuard::nativeEventFilter(const QByteArray& type, void* message,
                                        qintptr* result)
{
#ifdef Q_OS_WIN
    if (type == "windows_generic_MSG" && message != nullptr && result != nullptr) {
        const auto* msg = static_cast<const MSG*>(message);
        if (msg->message == WM_QUERYENDSESSION && asked()) {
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
