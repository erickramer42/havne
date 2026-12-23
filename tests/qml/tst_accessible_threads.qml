
import QtQuick
import QtTest
import App
import AppTest

TestCase {
    id: testCase
    name: "AccessibleThreads"
    when: windowShown

    Component { id: mainComponent; Main {} }
    Component { id: pageComponent; HomePage {} }

    function init() {
        failOnWarning(new RegExp("^qrc:/qt/qml/App/"))
        failOnWarning(/Cannot create children for a parent that is in a different thread/)
    }

    function cleanup() {
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
    }

    function loadPage() {
        const page = createTemporaryObject(pageComponent, testCase.parent,
                                           { width: 400, height: 800 })
        verify(page, "Home loads")
        verify(waitForPolish(page), "laid out")
    }

    function test_startup_as_main_runs_it_then_activation_from_another_thread() {
        Harness.holdAccessibility()
        verify(Harness.accessibilityActive(), "the hold turns it active")
        const main = createTemporaryObject(mainComponent, testCase)
        verify(main, "Main loads")
        verify(waitForPolish(main), "laid out")
        Harness.accessibilityWindowLoaded()
        Harness.setAccessibilityOffThread(true)
        verify(Harness.accessibilityActive())
    }

    function test_after_the_window_loaded_turning_it_off_stays_off() {
        Harness.holdAccessibility()
        Harness.accessibilityWindowLoaded()
        verify(Harness.accessibilityActive(), "active through the release")
        Harness.setAccessibilityOffThread(false)
        wait(50)
        verify(!Harness.accessibilityActive(), "the hold no longer turns it back on")
    }

    function test_page_built_under_the_hold_alone() {
        Harness.holdAccessibility()
        loadPage()
        Harness.setAccessibilityOffThread(true)
    }

    function test_turned_inactive_the_hold_turns_it_active_again() {
        Harness.holdAccessibility()
        Harness.setAccessibilityOffThread(false)
        tryVerify(() => Harness.accessibilityActive(), 5000, "active again")
        loadPage()
        Harness.setAccessibilityOffThread(true)
    }
}
