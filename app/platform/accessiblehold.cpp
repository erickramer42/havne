#include "accessiblehold.h"

AccessibleHold::AccessibleHold(QObject* parent) : QObject(parent)
{
    QAccessible::installActivationObserver(this);
    QAccessible::setActive(true);
}

AccessibleHold::~AccessibleHold()
{
    QAccessible::removeActivationObserver(this);
}

void AccessibleHold::windowLoaded()
{
    QAccessible::setActive(true);
}

void AccessibleHold::accessibilityActiveChanged(bool active)
{
    if (!active) {
        reactivateOnOwnThread();
    }
}

void AccessibleHold::reactivateOnOwnThread()
{
    QMetaObject::invokeMethod(
        this, [] { QAccessible::setActive(true); }, Qt::QueuedConnection);
}
