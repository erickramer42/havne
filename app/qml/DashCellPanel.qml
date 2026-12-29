
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

GaugeCard {
    id: panelCard
    required property DashboardPage host
    objectName: "dashCellPanel"
    readonly property real touchMin: Theme.touchTarget
    readonly property var cell: panelCard.host.selectedCell
    readonly property string kind: cell ? cell.kind : ""
    readonly property SignalHub.Entry entry: panelCard.host.signalHub.lookup(panelCard.host.lookupRefs(cell && cell.refs ? cell.refs : []))
    readonly property int unitSystem: panelCard.host.systemOf(entry)
    readonly property string unitShown: cell ? panelCard.host.shownUnit(cell.unit ?? "", unitSystem) : ""
    readonly property var range: DashboardEdit.defaultRange(cell ? cell.unit ?? "" : "")
    readonly property int listedDecimals: {
        const refs = cell && Array.isArray(cell.refs) ? cell.refs : []
        for (const r of panelCard.host.addFlowPart.profileRows) {
            if (refs.indexOf(r.ref) >= 0)
                return r.decimals
        }
        return 0
    }
    readonly property int decimalsNow: cell && cell.options && cell.options.decimals !== undefined
                                       ? cell.options.decimals
                                       : entry ? entry.decimals : listedDecimals
    readonly property bool phone: panelCard.host.form === "phone"
    readonly property bool narrow: phone || width < 480
    readonly property bool hasZoneLevel: {
        const o = cell && cell.options ? cell.options : null
        if (o === null)
            return false
        for (const k of ["coldBelow", "warnBelow", "dangerBelow", "warnFrom", "dangerFrom"]) {
            if (typeof o[k] === "number" && isFinite(o[k]))
                return true
        }
        return false
    }
    readonly property bool hasSignal: kind !== "blank"
    readonly property bool drawsValue: hasSignal && kind !== "shift-light"
    readonly property string name: cell && cell.label ? cell.label
                                   : (panelCard.host.kindNames[kind] ?? kind)
    implicitHeight: panelColumn.implicitHeight + 2 * padding
    padding: 12

    ColumnLayout {
        id: panelColumn
        width: parent.width
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.pixelSize: Theme.fontBody
                font.bold: true
                color: Theme.text
                text: (panelCard.host.kindNames[panelCard.kind] ?? panelCard.kind)
                      + (panelCard.cell && panelCard.cell.label ? ": " + panelCard.cell.label : "")
            }
            ThemedButton {
                objectName: "panelClose"
                text: qsTr("Close")
                onClicked: panelCard.host.closePanel()
            }
        }

        DashCell {
            host: panelCard.host
            objectName: "panelPreview"
            visible: panelCard.hasSignal
            cell: panelCard.cell
            shown: false
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: panelCard.kind === "bar" || panelCard.kind === "shift-light"
                                   || panelCard.kind === "segments" || panelCard.kind === "sparkline" ? 200 : 120
            Layout.preferredHeight: panelCard.kind === "shift-light" ? 40
                                  : panelCard.kind === "segments" || panelCard.kind === "sparkline" ? 100
                                  : panelCard.kind === "bar" || panelCard.kind === "seven-segment" ? 70 : 120
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ThemedButton {
                objectName: "panelCopy"
                Layout.fillWidth: true
                text: qsTr("Copy")
                onClicked: panelCard.host.copySelected()
            }
            ThemedButton {
                objectName: "panelPaste"
                Layout.fillWidth: true
                enabled: panelCard.host.canPaste
                text: qsTr("Paste after")
                onClicked: panelCard.host.pasteAfter(panelCard.host.selected)
            }
            ThemedButton {
                objectName: "panelAlert"
                readonly property var condition:
                    panelCard.host.alertOf(panelCard.cell, panelCard.cell && panelCard.cell.label
                                 ? panelCard.cell.label
                                 : panelCard.entry !== null ? panelCard.entry.name : panelCard.name)
                readonly property bool mismatch:
                    panelCard.entry !== null && panelCard.entry.unit !== ""
                    && panelCard.unitShown !== "" && panelCard.entry.unit !== panelCard.unitShown
                visible: panelCard.drawsValue && condition !== null && !mismatch
                Layout.fillWidth: true
                text: qsTr("Alert")
                Accessible.name: qsTr("Make an alert from this gauge's levels")
                onClicked: panelCard.host.alertRequested(condition)
            }
        }
        Label {
            textFormat: Text.PlainText
            objectName: "dashAlertNote"
            visible: panelCard.host.alertNote !== ""
            text: panelCard.host.alertNote
            color: Theme.danger
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }

        GridLayout {
            Layout.fillWidth: true
            columns: panelCard.narrow ? 2 : 4
            columnSpacing: 8
            rowSpacing: 8

            Caption { visible: panelCard.hasSignal; text: qsTr("Label") }
            ThemedTextField {
                id: labelField
                objectName: "panelLabel"
                visible: panelCard.hasSignal
                Layout.fillWidth: true
                Layout.preferredHeight: Theme.touchTarget
                maximumLength: DashboardBook.maxLabel
                text: panelCard.cell && panelCard.cell.label ? panelCard.cell.label : ""
                onEditingFinished: {
                    panelCard.host.editsPart.setLabel(text)
                    text = Qt.binding(() => panelCard.cell && panelCard.cell.label
                                            ? panelCard.cell.label : "")
                }
            }
            Caption { visible: panelCard.hasSignal; text: qsTr("Signal") }
            RowLayout {
                visible: panelCard.hasSignal
                Layout.fillWidth: true
                spacing: 8
                ThemedButton {
                    objectName: "panelSignal"
                    Layout.fillWidth: true
                    text: qsTr("Change signal")
                    onClicked: panelCard.host.addFlowPart.changeSignal()
                }
                ThemedButton {
                    objectName: "panelKind"
                    Layout.fillWidth: true
                    text: qsTr("Change kind")
                    onClicked: panelCard.host.addFlowPart.changeKind()
                }
            }

            Caption {
                objectName: "panelSignalName"
                visible: panelCard.hasSignal && panelCard.entry !== null
                Layout.fillWidth: true
                Layout.columnSpan: panelCard.narrow ? 2 : 4
                Layout.preferredWidth: 0
                elide: Text.ElideRight
                text: panelCard.entry ? qsTr("Signal: %1").arg(panelCard.entry.signalLabel) : ""
            }
            Caption {
                objectName: "panelFromCaption"
                visible: panelCard.hasSignal
                text: panelCard.kind === "shift-light"
                      ? qsTr("First light at (%1)").arg(panelCard.unitShown)
                      : qsTr("From (%1)").arg(panelCard.unitShown)
            }
            OptionField {
                objectName: "panelFrom"
                visible: panelCard.hasSignal
                option: "from"
                clearable: false
                fallback: panelCard.range.from
            }
            Caption {
                objectName: "panelToCaption"
                visible: panelCard.hasSignal
                text: panelCard.kind === "shift-light"
                      ? qsTr("Shift at (%1)").arg(panelCard.unitShown)
                      : qsTr("To (%1)").arg(panelCard.unitShown)
            }
            OptionField {
                objectName: "panelTo"
                visible: panelCard.hasSignal
                option: "to"
                clearable: false
                fallback: panelCard.range.to
            }
            Caption {
                objectName: "panelRangeGuess"
                readonly property var g: panelCard.host.addFlowPart.guessed
                visible: panelCard.hasSignal && g !== null && panelCard.cell !== null
                         && g.page === panelCard.host.pageIndex && g.index === panelCard.host.selected
                         && g.ref === (panelCard.cell.refs ?? [])[0]
                         && panelCard.cell.options !== undefined
                         && panelCard.cell.options.from === g.from && panelCard.cell.options.to === g.to
                Layout.fillWidth: true
                Layout.columnSpan: panelCard.narrow ? 2 : 4
                Layout.preferredWidth: 0
                wrapMode: Text.WordWrap
                text: qsTr("Range guessed: set From and To.")
            }
            Caption {
                objectName: "panelShiftHint"
                visible: panelCard.kind === "shift-light"
                Layout.fillWidth: true
                Layout.columnSpan: panelCard.narrow ? 2 : 4
                Layout.preferredWidth: 0
                wrapMode: Text.WordWrap
                text: qsTr("The lights fill green, amber, red between the two and flash at the shift point.")
            }

            Caption { objectName: "panelColdBelowCaption"; visible: panelCard.drawsValue; text: qsTr("Cold below") }
            OptionField { objectName: "panelColdBelow"; visible: panelCard.drawsValue; option: "coldBelow" }
            Caption { objectName: "panelWarnBelowCaption"; visible: panelCard.drawsValue; text: qsTr("Warning below") }
            OptionField { objectName: "panelWarnBelow"; visible: panelCard.drawsValue; option: "warnBelow" }
            Caption { objectName: "panelDangerBelowCaption"; visible: panelCard.drawsValue; text: qsTr("Danger below") }
            OptionField { objectName: "panelDangerBelow"; visible: panelCard.drawsValue; option: "dangerBelow" }
            Caption { objectName: "panelWarnFromCaption"; visible: panelCard.drawsValue; text: qsTr("Warning from") }
            OptionField { objectName: "panelWarnFrom"; visible: panelCard.drawsValue; option: "warnFrom" }
            Caption { objectName: "panelDangerFromCaption"; visible: panelCard.drawsValue; text: qsTr("Danger from") }
            OptionField { objectName: "panelDangerFrom"; visible: panelCard.drawsValue; option: "dangerFrom" }

            Caption { objectName: "panelDecimalsCaption"; visible: panelCard.drawsValue; text: qsTr("Decimals") }
            SpinBox {
                objectName: "panelDecimals"
                visible: panelCard.drawsValue
                Accessible.name: qsTr("Decimals")
                Layout.preferredHeight: Theme.touchTarget
                from: 0
                to: 6
                value: panelCard.decimalsNow
                onValueModified: panelCard.host.editsPart.setOptions({ decimals: value })
            }

            Caption { text: qsTr("Columns") }
            SpinBox {
                objectName: "panelW"
                Accessible.name: qsTr("Columns")
                Layout.preferredHeight: Theme.touchTarget
                from: 1
                to: DashboardBook.maxColumns
                value: panelCard.cell ? panelCard.cell.w : 1
                onValueModified: panelCard.host.editsPart.resize(value, panelCard.cell.h)
            }
            Caption { text: panelCard.host.phoneForm ? qsTr("Height") : qsTr("Rows") }
            SpinBox {
                objectName: "panelH"
                Accessible.name: panelCard.host.phoneForm ? qsTr("Height") : qsTr("Rows")
                textFromValue: v => panelCard.host.phoneForm ? DashboardEdit.heightInColumns(v) : String(v)
                Layout.preferredHeight: Theme.touchTarget
                from: panelCard.host.phoneForm && panelCard.cell
                      ? Math.min(panelCard.host.spanScale, panelCard.cell.h) : 1
                to: panelCard.host.phoneForm ? DashboardBook.maxRows
                    : Math.max(DashboardBook.format1MaxRows, panelCard.cell ? panelCard.cell.h : 1)
                stepSize: panelCard.host.spanScale
                value: panelCard.cell ? panelCard.cell.h : 1
                onValueModified: panelCard.host.editsPart.resize(panelCard.cell.w, panelCard.host.phoneForm
                    ? DashboardEdit.stepRows(panelCard.cell.h, value > panelCard.cell.h)
                    : value)
            }

            ThemedCheckBox {
                objectName: "panelPeak"
                Layout.columnSpan: panelCard.narrow ? 2 : 4
                text: qsTr("Peak hold")
                Accessible.name: qsTr("Peak hold")
                visible: panelCard.host.peakKinds.indexOf(panelCard.kind) >= 0
                implicitHeight: Math.max(implicitIndicatorHeight + topPadding + bottomPadding,
                                         Theme.touchTarget)
                checked: panelCard.cell && panelCard.cell.options
                         ? panelCard.cell.options.peak === true : false
                onToggled: panelCard.host.editsPart.setOptions({ peak: checked })
            }

            Caption { visible: panelCard.kind === "analog"; text: qsTr("Major step") }
            OptionField {
                objectName: "panelMajorStep"
                visible: panelCard.kind === "analog"
                option: "majorStep"
                converted: false
            }
            Caption { visible: panelCard.kind === "analog"; text: qsTr("Caption") }
            ThemedTextField {
                objectName: "panelCaption"
                visible: panelCard.kind === "analog"
                Layout.fillWidth: true
                Layout.preferredHeight: Theme.touchTarget
                maximumLength: 40
                readonly property string current: panelCard.cell && panelCard.cell.options
                                                  && panelCard.cell.options.caption
                                                  ? panelCard.cell.options.caption : ""
                text: current
                onEditingFinished: {
                    panelCard.host.editsPart.setOptions({ caption: text === "" ? null : text })
                    text = Qt.binding(() => current)
                }
            }
            Caption { visible: panelCard.kind === "digital"; text: qsTr("Description") }
            ThemedTextField {
                objectName: "panelDescription"
                visible: panelCard.kind === "digital"
                Layout.fillWidth: true
                Layout.preferredHeight: Theme.touchTarget
                maximumLength: 80
                readonly property string current: panelCard.cell && panelCard.cell.options
                                                  && panelCard.cell.options.description
                                                  ? panelCard.cell.options.description : ""
                text: current
                onEditingFinished: {
                    panelCard.host.editsPart.setOptions({ description: text === "" ? null : text })
                    text = Qt.binding(() => current)
                }
            }
            Caption { visible: panelCard.kind === "segments"; text: qsTr("Cells") }
            SpinBox {
                objectName: "panelCells"
                Accessible.name: qsTr("Cells")
                visible: panelCard.kind === "segments"
                Layout.preferredHeight: Theme.touchTarget
                from: 2
                to: 64
                value: panelCard.cell && panelCard.cell.options
                       && panelCard.cell.options.cells !== undefined
                       ? panelCard.cell.options.cells : 24
                onValueModified: panelCard.host.editsPart.setOptions({ cells: value })
            }
            Caption { visible: panelCard.kind === "segments"; text: qsTr("Curve") }
            OptionField {
                objectName: "panelRise"
                Accessible.name: qsTr("Curve")
                visible: panelCard.kind === "segments"
                option: "rise"
                converted: false
                fallback: 1.6
            }
            Caption { visible: panelCard.kind === "seven-segment"; text: qsTr("Digits") }
            SpinBox {
                objectName: "panelDigits"
                Accessible.name: qsTr("Digits")
                visible: panelCard.kind === "seven-segment"
                Layout.preferredHeight: Theme.touchTarget
                from: 1
                to: 8
                value: panelCard.cell && panelCard.cell.options
                       && panelCard.cell.options.digits !== undefined
                       ? panelCard.cell.options.digits : panelCard.host.selectedDigits
                onValueModified: panelCard.host.editsPart.setOptions({ digits: value })
            }
            Caption { visible: panelCard.kind === "sparkline"; text: qsTr("Window (s)") }
            SpinBox {
                objectName: "panelWindow"
                Accessible.name: qsTr("Window (s)")
                visible: panelCard.kind === "sparkline"
                Layout.preferredHeight: Theme.touchTarget
                from: 10
                to: 120
                stepSize: 10
                value: panelCard.cell && panelCard.cell.options
                       && panelCard.cell.options.window !== undefined
                       ? panelCard.cell.options.window : 30
                onValueModified: panelCard.host.editsPart.setOptions({ window: value })
            }
            Caption { visible: panelCard.kind === "bar"; text: qsTr("Standing up") }
            Switch {
                objectName: "panelVertical"
                Accessible.name: qsTr("Standing up")
                visible: panelCard.kind === "bar"
                implicitHeight: Math.max(implicitIndicatorHeight + topPadding + bottomPadding,
                                         Theme.touchTarget)
                checked: panelCard.cell && panelCard.cell.options
                         ? panelCard.cell.options.vertical === true : false
                onToggled: {
                    const on = checked
                    const c = panelCard.cell
                    const s = panelCard.host.spanScale
                    let base = panelCard.host.doc
                    if (c && on && c.w === 2 * s && c.h === 2 * s)
                        base = DashboardEdit.resizeCell(base, panelCard.host.pageIndex, panelCard.host.selected, s, 4 * s)
                    else if (c && !on && c.w === s && c.h === 4 * s)
                        base = DashboardEdit.resizeCell(base, panelCard.host.pageIndex, panelCard.host.selected, 2 * s, 2 * s)
                    panelCard.host.editsPart.setOptions({ vertical: on }, base)
                }
            }
            Caption { visible: panelCard.kind === "bar"; text: qsTr("Scale marks") }
            Switch {
                objectName: "panelMarks"
                Accessible.name: qsTr("Scale marks")
                visible: panelCard.kind === "bar"
                implicitHeight: Math.max(implicitIndicatorHeight + topPadding + bottomPadding,
                                         Theme.touchTarget)
                checked: panelCard.cell && panelCard.cell.options
                         ? panelCard.cell.options.marks !== false : true
                onToggled: panelCard.host.editsPart.setOptions({ marks: checked })
            }
            Caption { visible: panelCard.kind === "shift-light"; text: qsTr("Lights") }
            SpinBox {
                objectName: "panelCount"
                Accessible.name: qsTr("Lights")
                visible: panelCard.kind === "shift-light"
                Layout.preferredHeight: Theme.touchTarget
                from: 1
                to: 32
                value: panelCard.cell && panelCard.cell.options
                       && panelCard.cell.options.count !== undefined
                       ? panelCard.cell.options.count : panelCard.host.selectedCount
                onValueModified: panelCard.host.editsPart.setOptions({ count: value })
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: panelCard.drawsValue
            spacing: 8

            Caption { Layout.alignment: Qt.AlignTop; Layout.topMargin: 10; text: qsTr("Color") }
            Flow {
                id: colorRow
                objectName: "panelColors"
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                Layout.minimumWidth: 0
                spacing: 8
                opacity: Theme.nightActive ? 0.45 : 1
                readonly property string current: panelCard.cell && panelCard.cell.options
                                                  && Theme.gaugeColorNames.indexOf(panelCard.cell.options.color) >= 0
                                                  ? panelCard.cell.options.color : ""
                readonly property string custom: panelCard.cell && panelCard.cell.options
                                                 && Theme.isGaugeHex(panelCard.cell.options.color)
                                                 ? panelCard.cell.options.color : ""
                property bool customOpen: false
                readonly property bool customShown: customOpen || custom !== ""
                Connections {
                    target: panelCard.host
                    function onSelectedChanged() { colorRow.customOpen = false }
                    function onPageIndexChanged() { colorRow.customOpen = false }
                }
                ThemedButton {
                    objectName: "panelColor_default"
                    text: qsTr("Default")
                    Accessible.name: qsTr("Default color")
                    checkable: true
                    checked: colorRow.current === "" && colorRow.custom === ""
                    onClicked: { colorRow.customOpen = false; panelCard.host.editsPart.setOptions({ color: null }) }
                }
                Repeater {
                    model: Theme.gaugeColorNames
                    AbstractButton {
                        id: swatch
                        required property string modelData
                        objectName: "panelColor_" + modelData
                        width: Theme.touchTarget
                        height: Theme.touchTarget
                        checkable: true
                        checked: colorRow.current === modelData
                        Accessible.name: qsTr("Color %1").arg(Theme.gaugeColorLabel(modelData))
                        onToggled: { toggle(); colorRow.customOpen = false; panelCard.host.editsPart.setOptions({ color: modelData }) }
                        contentItem: Item {}
                        background: Rectangle {
                            anchors.centerIn: parent
                            width: Math.min(parent.width, 32)
                            height: width
                            radius: 6
                            color: Theme.gaugeSwatch(swatch.modelData)
                            border.width: swatch.checked ? 3 : 1
                            border.color: swatch.checked ? Theme.text : Theme.outline
                        }
                    }
                }
                ThemedButton {
                    objectName: "panelColor_custom"
                    text: qsTr("Custom...")
                    Accessible.name: qsTr("Custom color")
                    checked: colorRow.customShown
                    onClicked: colorRow.customOpen = !colorRow.customShown || colorRow.custom === ""
                }
            }
        }

        RowLayout {
            id: customRow
            objectName: "panelColorCustom"
            Layout.fillWidth: true
            visible: panelCard.drawsValue && colorRow.customShown
            spacing: 4
            readonly property color base: colorRow.custom !== "" ? colorRow.custom
                : Theme.gaugeColor(panelCard.cell && panelCard.cell.options ? panelCard.cell.options.color : "") || Theme.gaugeValue
            function channel(i) { return Math.round([base.r, base.g, base.b][i] * 255) }
            property bool edited: false
            function typed() {
                let out = "#"
                for (const f of [fieldR, fieldG, fieldB]) {
                    const t = f.text.trim()
                    if (!/^[0-9]{1,3}$/.test(t) || Number(t) > 255)
                        return ""
                    out += (Number(t) < 16 ? "0" : "") + Number(t).toString(16)
                }
                return out
            }
            readonly property string previewHex: { void fieldR.text; void fieldG.text; void fieldB.text; return typed() }
            function rebind() {
                edited = false
                fieldR.text = Qt.binding(() => String(customRow.channel(0)))
                fieldG.text = Qt.binding(() => String(customRow.channel(1)))
                fieldB.text = Qt.binding(() => String(customRow.channel(2)))
            }
            function commit() {
                const hex = typed()
                if (hex === "")
                    return
                if (edited || !Qt.colorEqual(hex, base))
                    panelCard.host.editsPart.setOptions({ color: hex })
                rebind()
            }
            Connections {
                target: colorRow
                function onCustomShownChanged() { customRow.rebind() }
            }
            Connections {
                target: panelCard.host
                function onSelectedChanged() { customRow.rebind() }
                function onPageIndexChanged() { customRow.rebind() }
            }
            Caption { text: "R" }
            ChannelField { id: fieldR; objectName: "panelColorR"; index: 0; row: customRow }
            Caption { text: "G" }
            ChannelField { id: fieldG; objectName: "panelColorG"; index: 1; row: customRow }
            Caption { text: "B" }
            ChannelField { id: fieldB; objectName: "panelColorB"; index: 2; row: customRow }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: customRow.visible
            spacing: 8
            Rectangle {
                objectName: "panelColorPreview"
                Layout.preferredWidth: 32
                Layout.preferredHeight: 32
                radius: 6
                color: customRow.previewHex !== "" ? customRow.previewHex : "transparent"
                border.width: 1
                border.color: Theme.outline
            }
            Caption {
                objectName: "panelColorWhy"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                visible: customRow.previewHex === ""
                color: Theme.danger
                text: qsTr("Each value is a whole number from 0 to 255")
            }
            Caption {
                objectName: "panelColorHard"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                readonly property var hardIn: customRow.previewHex === "" ? []
                    : Theme.lookNames.filter(l => Theme.gaugeContrast(customRow.previewHex, l) < 3)
                visible: hardIn.length > 0
                text: hardIn[0] === "dark" ? qsTr("Hard to read in Dark") : qsTr("Hard to read in Light")
            }
        }

        Caption {
            objectName: "panelColorNight"
            Layout.fillWidth: true
            visible: panelCard.drawsValue && Theme.nightActive
            wrapMode: Text.Wrap
            text: qsTr("Night draws every gauge in its own tint")
        }

        Caption {
            objectName: "panelColorZones"
            Layout.fillWidth: true
            visible: panelCard.drawsValue && !Theme.nightActive
                     && (colorRow.current !== "" || colorRow.custom !== "")
                     && panelCard.hasZoneLevel
            wrapMode: Text.Wrap
            text: qsTr("A zone's color replaces this one while its level is reached")
        }

        GridLayout {
            Layout.fillWidth: true
            columns: panelCard.narrow ? 2 : 4
            columnSpacing: 8
            rowSpacing: 8
            ThemedButton {
                objectName: "panelEarlier"
                Layout.fillWidth: true
                enabled: panelCard.host.selected > 0
                text: qsTr("Move earlier")
                onClicked: panelCard.host.editsPart.moveTo(panelCard.host.selected - 1)
            }
            ThemedButton {
                objectName: "panelLater"
                Layout.fillWidth: true
                enabled: panelCard.host.selected < panelCard.host.shownCells.length - 1
                text: qsTr("Move later")
                onClicked: panelCard.host.editsPart.moveTo(panelCard.host.selected + 1)
            }
            ThemedButton {
                objectName: "panelStart"
                Layout.fillWidth: true
                enabled: panelCard.host.selected > 0
                text: qsTr("To the start")
                onClicked: panelCard.host.editsPart.moveTo(0)
            }
            ThemedButton {
                objectName: "panelEnd"
                Layout.fillWidth: true
                enabled: panelCard.host.selected < panelCard.host.shownCells.length - 1
                text: qsTr("To the end")
                onClicked: panelCard.host.editsPart.moveTo(panelCard.host.shownCells.length - 1)
            }
        }

        ThemedButton {
            objectName: "panelRemove"
            flat: true
            text: qsTr("Remove")
            Accessible.name: qsTr("Remove %1").arg(panelCard.name)
            onClicked: panelCard.host.editsPart.removeCell(panelCard.host.selected)
        }
    }

    component OptionField: ThemedTextField {
        id: field
        required property string option
        property bool converted: true
        property bool clearable: true
        property real fallback: NaN
        readonly property var cell: panelCard.host.selectedCell
        readonly property var value: {
            const o = cell && cell.options ? cell.options[field.option] : undefined
            return o !== undefined ? o : field.fallback
        }
        readonly property var entry: cell ? panelCard.host.signalHub.lookup(panelCard.host.lookupRefs(cell.refs ?? [])) : null
        readonly property int places: panelCard.decimalsNow + 1
        readonly property string shownText: cell === null ? ""
            : converted ? panelCard.host.fieldText(panelCard.host.shown(cell.unit ?? "", value, panelCard.unitSystem), places)
                        : panelCard.host.fieldText(value)
        Layout.fillWidth: true
        Layout.preferredHeight: Theme.touchTarget
        text: shownText
        inputMethodHints: Qt.ImhFormattedNumbersOnly
        property real stepSize: NaN
        readonly property bool stepped: (Theme.compact || panelCard.host.phoneForm) && cell !== null
        readonly property real stepBy: {
            if (isFinite(field.stepSize))
                return field.stepSize
            const u = cell ? cell.unit ?? "" : ""
            const own = cell && cell.options ? cell.options : {}
            const from = isFinite(own.from) ? own.from : panelCard.range.from
            const to = isFinite(own.to) ? own.to : panelCard.range.to
            const span = converted ? Math.abs(panelCard.host.shown(u, to, panelCard.unitSystem)
                                              - panelCard.host.shown(u, from, panelCard.unitSystem))
                                   : Math.abs(to - from)
            const raw = Math.max(span, 1) / 20
            return Math.max(Math.pow(10, -field.places), Math.pow(10, Math.floor(Math.log10(raw))))
        }
        rightPadding: stepped ? 2 * Theme.touchTarget : 8
        function commit() {
            const t = text.trim()
            if (t === "" && clearable) {
                panelCard.host.editsPart.setOptions({ [option]: null })
            } else {
                const v = Number(t)
                if (t !== "" && isFinite(v))
                    panelCard.host.editsPart.setOptions({ [option]: converted ? panelCard.host.stored(cell.unit ?? "", v, panelCard.unitSystem) : v })
            }
            text = Qt.binding(() => field.shownText)
        }
        function nudge(direction) {
            const now = Number(text.trim())
            const unset = value === null || value === undefined || isNaN(value)
            const from = isFinite(now) && text.trim() !== "" ? now
                       : converted ? panelCard.host.shown(cell.unit ?? "", unset ? panelCard.range.from : value, panelCard.unitSystem)
                                   : (unset ? 0 : value)
            const next = Math.round((from + direction * stepBy) / stepBy * 1e6) / 1e6 * stepBy
            text = panelCard.host.fieldText(next, places)
            commit()
        }
        onEditingFinished: commit()
        Row {
            visible: field.stepped
            anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
            Repeater {
                model: [-1, 1]
                delegate: ThemedButton {
                    required property int modelData
                    objectName: "step" + (modelData < 0 ? "Less_" : "More_") + field.objectName
                    flat: true
                    width: Theme.touchTarget
                    height: parent.height
                    text: modelData < 0 ? "\u2212" : "+"
                    Accessible.name: modelData < 0 ? qsTr("Lower the value") : qsTr("Raise the value")
                    onClicked: field.nudge(modelData)
                }
            }
        }
    }

    component ChannelField: ThemedTextField {
        required property int index
        required property var row
        Layout.fillWidth: true
        Layout.minimumWidth: 40
        Layout.preferredWidth: 64
        Layout.preferredHeight: Theme.touchTarget
        inputMethodHints: Qt.ImhDigitsOnly
        maximumLength: 3
        text: String(row.channel(index))
        Accessible.name: [qsTr("Red value of the color, 0 to 255"), qsTr("Green value of the color, 0 to 255"),
                          qsTr("Blue value of the color, 0 to 255")][index]
        onTextEdited: row.edited = true
        onEditingFinished: row.commit()
    }

    component Caption: Label {
        textFormat: Text.PlainText
        color: Theme.textDim
        font.pixelSize: Theme.fontCaption
    }
}
