
import QtQuick
import QtQuick.Layouts

ThemedButton {
    compact: Theme.compact
    Layout.minimumWidth: Theme.compact ? Theme.touchTarget : 0
    topInset: Theme.compact ? 6 : 0
    bottomInset: Theme.compact ? 6 : 0
}
