#include "accessiblehold.h"

AccessibleHold::AccessibleHold(QObject* parent) : QObject(parent)
{
    QAccessible::installActivationObserver(this);
    QAccessible::setActive(true);
}

AccessibleHold::~AccessibleHold()
{
    if (!m_released.load(std::memory_order_acquire)) {
        QAccessible::removeActivationObserver(this);
    }
}

void AccessibleHold::windowLoaded()
{
    if (m_released.load(std::memory_order_acquire)) {
        return;
    }
    m_released.store(true, std::memory_order_release);
    QAccessible::removeActivationObserver(this);
    QAccessible::setActive(false);
    QAccessible::setActive(true);
}

void AccessibleHold::accessibilityActiveChanged(bool active)
{
    if (!active && !m_released.load(std::memory_order_acquire)) {
        reactivateOnOwnThread();
    }
}

void AccessibleHold::reactivateOnOwnThread()
{
    QMetaObject::invokeMethod(
        this,
        [this] {
            if (!m_released.load(std::memory_order_acquire)) {
                QAccessible::setActive(true);
            }
        },
        Qt::QueuedConnection);
}
