#include "accessiblehold.h"

AccessibleHold::AccessibleHold(QObject* parent) : QObject(parent)
{
    QAccessible::installActivationObserver(this);
    QAccessible::setActive(true);
}

AccessibleHold::~AccessibleHold()
{
    if (!m_released) {
        QAccessible::removeActivationObserver(this);
    }
}

void AccessibleHold::windowLoaded()
{
    if (m_released) {
        return;
    }
    m_released = true;
    QAccessible::removeActivationObserver(this);
    QAccessible::setActive(false);
    QAccessible::setActive(true);
}

void AccessibleHold::accessibilityActiveChanged(bool active)
{
    if (!active && !m_released) {
        reactivateOnOwnThread();
    }
}

void AccessibleHold::reactivateOnOwnThread()
{
    QMetaObject::invokeMethod(
        this,
        [this] {
            if (!m_released) {
                QAccessible::setActive(true);
            }
        },
        Qt::QueuedConnection);
}
