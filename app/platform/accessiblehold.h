#pragma once

#include <QAccessible>
#include <QObject>

#include <atomic>

// trap: Qt 6.12's Android plugin turns accessibility active from Android's thread, and a control without its Accessible object makes it on that thread; made before any QML, this keeps it active from the GUI thread so each control makes it as it is built
class AccessibleHold : public QObject, public QAccessible::ActivationObserver
{
public:
    explicit AccessibleHold(QObject* parent = nullptr);
    ~AccessibleHold() override;

    // trap: Qt makes an ApplicationWindow's content control itself and never completes it as a component, so it makes its object only on an activation, and setActive is a no-op on an unchanged state: call this on the GUI thread once the window is loaded; it ends the hold and toggles the state so that activation fires, after which Android's own on and off are left alone
    void windowLoaded();

    void accessibilityActiveChanged(bool active) override;

private:
    std::atomic<bool> m_released{false};
    void reactivateOnOwnThread();
};
