#pragma once

#include <QAccessible>
#include <QObject>

// trap: Qt 6.12's Android plugin turns accessibility active from Android's thread, and a control without its Accessible object makes it on that thread; made before any QML, this keeps it active from the GUI thread so each control makes it as it is built
class AccessibleHold : public QObject, public QAccessible::ActivationObserver
{
public:
    explicit AccessibleHold(QObject* parent = nullptr);
    ~AccessibleHold() override;

    // trap: Qt makes an ApplicationWindow's content control itself and never completes it as a component, so it makes its object only on an activation: call this on the GUI thread once the window is loaded
    void windowLoaded();

    void accessibilityActiveChanged(bool active) override;

private:
    void reactivateOnOwnThread();
};
