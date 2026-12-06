import QtQuick
import QtTest
import App
import AppTest

TestCase {
    id: testCase
    name: "Components"
    when: windowShown
    width: 400
    height: 300

    Component {
        id: buttonHostMaker
        Item {
            id: host
            property real touchMin: 0
            property bool state: false
            property alias primary: primary
            property alias secondary: secondary
            property alias quiet: quiet
            property alias chosen: chosen
            property alias compactQuiet: compactQuiet
            property alias shortQuiet: shortQuiet
            width: 400
            height: 300
            Column {
                spacing: 8
                ThemedButton { id: secondary; text: "Refresh" }
                ThemedButton { id: primary; text: "Connect"; highlighted: true }
                ThemedButton { id: quiet; text: "Reset peaks"; flat: true }
                ThemedButton {
                    id: chosen
                    text: "Metric"
                    checkable: true
                    checked: host.state
                    onClicked: host.state = true
                }
                ThemedButton { id: shortQuiet; text: "OK"; flat: true }
                ThemedButton { id: compactQuiet; text: "Reset peaks"; flat: true; compact: true }
            }
        }
    }

    Component {
        id: fieldHostMaker
        Item {
            id: host
            property real touchMin: 0
            property alias field: field
            property alias other: other
            property alias box: box
            property alias longBox: longBox
            property alias bare: bare
            width: 400
            height: 300
            Column {
                spacing: 8
                ThemedTextField { id: field; width: 200; placeholderText: "Find" }
                ThemedTextField { id: other; width: 200; text: "abc" }
                ThemedCheckBox { id: box; text: "Plotted" }
                ThemedCheckBox { id: bare }
                ThemedCheckBox { id: longBox; width: 120; text: "A label long enough to need a second line" }
            }
        }
    }

    Component {
        id: rowMaker
        Item {
            id: host
            property alias row: row
            property alias first: first
            property alias second: second
            property string picked: "a"
            width: 400
            height: 100
            SegmentRow {
                id: row
                SegmentButton {
                    id: first
                    text: "One"
                    selected: host.picked === "a"
                    onClicked: host.picked = "a"
                }
                SegmentButton {
                    id: second
                    text: "Two"
                    selected: host.picked === "b"
                    onClicked: host.picked = "b"
                }
            }
        }
    }

    Component {
        id: recordingsMaker
        RecordingsPage { width: 900; height: 900 }
    }

    Component {
        id: settingsMaker
        SettingsPage { width: 1000; height: 1400 }
    }

    function made(maker, touchMin) {
        const h = createTemporaryObject(maker, testCase.parent, { touchMin: touchMin })
        verify(h)
        waitForPolish(h)
        return h
    }
    function buttonHost(touchMin) { return made(buttonHostMaker, touchMin) }
    function fieldHost(touchMin) { return made(fieldHostMaker, touchMin) }
    function sameColor(actual, expected, what) {
        verify(Qt.colorEqual(actual, expected), what + ": " + actual + ", expected " + expected)
    }
    function usePalette(name) {
        const night = Theme.nightPalettes.indexOf(name) >= 0
        Theme.night = night ? "on" : "off"
        if (night)
            Theme.nightStyle = name === "nightRed" ? "red" : "amber"
        else
            Theme.look = name
    }
    function everyPalette() {
        return Theme.paletteNames.map(n => ({ tag: n, name: n }))
    }
    function cleanup() {
        Theme.night = "off"
        Theme.nightStyle = "amber"
        Theme.look = "dark"
    }

    function test_theRanksDrawTheirFills() {
        const h = buttonHost(0)
        sameColor(h.secondary.background.color, Theme.elevated, "secondary fill")
        sameColor(h.secondary.contentItem.color, Theme.text, "secondary text")
        sameColor(h.primary.background.color, Theme.primary, "primary fill")
        sameColor(h.primary.contentItem.color, Theme.textOnPrimary, "primary text")
        compare(h.quiet.background.color.a, 0, "a quiet button has no fill")
        sameColor(h.quiet.contentItem.color, Theme.text, "quiet text is the text color, not dim")
        sameColor(h.chosen.background.color, Theme.elevated, "an unchosen choice is secondary")
        h.state = true
        sameColor(h.chosen.background.color, Theme.elevatedLight, "a chosen choice's fill")
        sameColor(h.chosen.contentItem.color, Theme.text, "a chosen choice's text")
        h.quiet.hoverEnabled = true
        mouseMove(h.quiet, 5, 5)
        tryVerify(() => h.quiet.hovered)
        sameColor(h.quiet.background.color, Theme.elevated, "a hovered quiet button")
    }

    function test_theRanksDrawTheirFillsInEveryPalette_data() { return everyPalette() }
    function test_theRanksDrawTheirFillsInEveryPalette(data) {
        usePalette(data.name)
        const h = buttonHost(0)
        sameColor(h.secondary.background.color, Theme.elevated, "secondary fill")
        sameColor(h.primary.background.color, Theme.primary, "primary fill")
        sameColor(h.primary.contentItem.color, Theme.textOnPrimary, "primary text")
        sameColor(h.quiet.contentItem.color, Theme.text, "quiet text")
        compare(h.quiet.background.color.a, 0, "quiet has no fill at rest")
        h.state = true
        sameColor(h.chosen.background.color, Theme.elevatedLight, "a chosen choice's fill")
        verify(!Qt.colorEqual(h.primary.hoverColor, Theme.primary), "primary hover differs")
        const lighter = h.primary.hoverColor.hslLightness > Theme.primary.hslLightness
        compare(lighter, Theme.primary.hslLightness <= 0.5, "hover direction")
    }

    function test_aDisabledPrimaryDrawsAsADisabledSecondary_data() { return everyPalette() }
    function test_aDisabledPrimaryDrawsAsADisabledSecondary(data) {
        usePalette(data.name)
        const h = buttonHost(0)
        h.primary.enabled = false
        sameColor(h.primary.background.color, Theme.elevated, "a disabled primary's fill")
        sameColor(h.primary.contentItem.color, Theme.text, "its text")
        fuzzyCompare(h.primary.opacity, 0.45, 0.001, "the disabled opacity")
        h.primary.enabled = true
        sameColor(h.primary.background.color, Theme.primary, "enabled, a primary again")
        sameColor(h.primary.contentItem.color, Theme.textOnPrimary, "its text")
    }

    function test_aSelectionWinsOverTheOtherRanks() {
        const h = buttonHost(0)
        h.primary.checkable = true
        h.primary.checked = true
        sameColor(h.primary.background.color, Theme.elevatedLight, "checked, though highlighted")
        h.quiet.checkable = true
        h.quiet.checked = true
        sameColor(h.quiet.background.color, Theme.elevatedLight, "checked, though flat")
        sameColor(h.quiet.contentItem.color, Theme.text, "its text")
    }

    function test_aClickOnTheChosenOneLeavesItChosen() {
        const h = buttonHost(0)
        compare(h.chosen.checked, false)
        mouseClick(h.chosen)
        compare(h.state, true, "another choice is checked through the page's onClicked")
        compare(h.chosen.checked, true)
        h.state = true
        mouseClick(h.chosen)
        compare(h.chosen.checked, true)
        mouseClick(h.chosen)
        compare(h.chosen.checked, true, "still chosen after a second click")
        h.state = false
        compare(h.chosen.checked, false, "the binding still drives it")
    }

    function test_everyRankKeepsTheTouchSize() {
        const h = buttonHost(48)
        for (const b of [h.secondary, h.primary, h.quiet, h.chosen, h.compactQuiet]) {
            verify(b.height >= 48, b.text + " is " + b.height + " tall")
        }
        verify(h.shortQuiet.width >= 48, "a quiet button is 48 wide at the least")
    }

    function test_aQuietButtonIsAsWideAsItsWordsPlusTwelve() {
        const h = buttonHost(0)
        verify(h.quiet.width <= h.quiet.implicitContentWidth + 12 + 0.5,
               "quiet is " + h.quiet.width + " for " + h.quiet.implicitContentWidth)
        verify(h.secondary.width >= 120, "secondary keeps its 120 px")
        verify(h.primary.width >= 120, "primary keeps its 120 px")
        verify(h.compactQuiet.width <= Math.max(40, h.compactQuiet.implicitContentWidth + 12) + 0.5,
               "compact keeps its bound")
    }

    function test_aFieldDrawsTheCardsControlsInEveryPalette_data() { return everyPalette() }
    function test_aFieldDrawsTheCardsControlsInEveryPalette(data) {
        usePalette(data.name)
        const h = fieldHost(0)
        sameColor(h.other.background.color, Theme.elevated, "fill")
        sameColor(h.other.background.border.color, Theme.outline, "border at rest")
        compare(h.other.background.border.width, 1)
        compare(h.other.background.radius, Theme.radius)
        sameColor(h.other.color, Theme.text, "text")
        sameColor(h.other.placeholderTextColor, Theme.textDim, "placeholder")
        h.other.forceActiveFocus()
        verify(h.other.activeFocus)
        sameColor(h.other.background.border.color, Theme.text, "the focus ring")
        compare(h.other.background.border.width, 2)
        verify(Math.abs(Theme.text.hslLightness - Theme.elevated.hslLightness) > 0.3,
               "the ring is told from the fill")
    }

    function test_theRingMovesWithTheFocus() {
        const h = fieldHost(0)
        h.field.forceActiveFocus()
        compare(h.field.background.border.width, 2)
        compare(h.other.background.border.width, 1)
        h.other.forceActiveFocus()
        compare(h.field.background.border.width, 1)
        compare(h.other.background.border.width, 2)
    }

    function test_aFieldIsAPhonesTouchSizeWhereTheTargetsAre() {
        const small = fieldHost(0)
        verify(small.field.height >= Theme.touchTarget, "at the theme's own target: " + small.field.height)
        const phone = fieldHost(48)
        verify(phone.field.height >= 48, "a page that asks for 48: " + phone.field.height)
        small.field.enabled = false
        compare(small.field.opacity, 0.45, "a disabled field is dimmed")
    }

    function test_aCheckBoxDrawsItsStateAndItsKeyboardRing() {
        const h = fieldHost(0)
        const ind = h.box.indicator
        compare(ind.width, 20)
        compare(ind.radius, Theme.radius)
        compare(ind.color.a, 0, "unchecked has no fill")
        sameColor(ind.border.color, Theme.outline, "unchecked border")
        compare(ind.children[0].visible, false, "no mark unchecked")
        h.box.checked = true
        sameColor(ind.color, Theme.primary, "checked fill")
        compare(ind.children[0].visible, true, "the mark")
        sameColor(ind.children[0].data[0].strokeColor, Theme.textOnPrimary, "the mark's color")
        h.box.checked = false
        compare(h.box.indicator.border.width, 1)
        sameColor(h.box.indicator.border.color, Theme.outline, "at rest")
        h.box.forceActiveFocus(Qt.TabFocusReason)
        verify(h.box.visualFocus, "tab focus")
        compare(h.box.indicator.border.width, 2)
        sameColor(h.box.indicator.border.color, Theme.text, "the ring")
        h.field.forceActiveFocus(Qt.MouseFocusReason)
        compare(h.box.indicator.border.width, 1, "a pointer focus leaves the ring off")
    }

    function test_aCheckBoxWithNoTextIsATouchsWidth() {
        const h = fieldHost(0)
        verify(h.bare.width >= Theme.touchTarget, "bare width " + h.bare.width)
        verify(h.box.width > 0 && h.box.contentItem.text !== "", "a box with text keeps its own")
        mouseClick(h.box, h.box.width - 4, h.box.height / 2)
        compare(h.box.checked, true, "a click on the text")
        mouseClick(h.box, 10, h.box.height / 2)
        compare(h.box.checked, false, "a click on the indicator")
    }

    function test_aCheckBoxIsAPhonesTouchSizeWhereAskedAndWrapsItsText() {
        const h = fieldHost(48)
        verify(h.box.height >= 48, "height " + h.box.height)
        verify(h.longBox.height > h.box.height, "a long label wraps: " + h.longBox.height)
        verify(h.longBox.contentItem.contentWidth <= h.longBox.width, "inside its width")
    }

    function test_theSharedLook_data() {
        return ["dark", "daylight"].map(n => ({ tag: n, look: n }))
    }
    function test_theSharedLook(data) {
        Theme.night = "off"
        Theme.look = data.look
        const h = createTemporaryObject(rowMaker, testCase.parent)
        verify(h)
        waitForPolish(h)
        sameColor(h.row.color, Theme.surface, "track fill")
        sameColor(h.row.border.color, Theme.hairline, "track edge")
        compare(h.row.border.width, 1)
        compare(h.row.radius, Theme.radius)
        sameColor(h.first.background.color, Theme.elevatedLight, "picked fill")
        compare(h.first.background.border.width, 1, "picked outline")
        sameColor(h.first.background.border.color, Theme.outline, "picked outline color")
        sameColor(h.first.contentItem.color, Theme.text, "picked label")
        compare(h.second.background.color.a, 0, "unpicked has no fill")
        compare(h.second.background.border.width, 0, "unpicked has no outline")
        sameColor(h.second.contentItem.color, Theme.textDim, "unpicked label")
        compare(h.first.mapToItem(h.row, 0, 0).x, 2)
        compare(h.second.x, h.first.x + h.first.width + 2, "2 px apart")
        h.second.clicked()
        compare(h.picked, "b")
        sameColor(h.second.background.color, Theme.elevatedLight, "picked moves")
        compare(h.first.background.border.width, 0)
    }

    function test_theRecordingsPagesSwitchesAreOnTheTrack_data() { return everyPalette() }
    function test_theRecordingsPagesSwitchesAreOnTheTrack(data) {
        usePalette(data.name)
        compare(Theme.active, data.name)
        const page = createTemporaryObject(recordingsMaker, testCase.parent)
        verify(page)
        for (const name of ["importKind_csv", "importKind_candump", "detailView_values",
                            "detailView_frames", "detailView_about", "framesTable_frames",
                            "framesTable_byId"]) {
            const segment = findChild(page, name)
            verify(segment, "no " + name)
            const track = segment.parent.parent
            sameColor(track.color, Theme.surface, name + ": track fill")
            verify(track.border !== undefined, name + ": its track has an edge")
            compare(track.border.width, 1, name + ": track edge")
            sameColor(track.border.color, Theme.hairline, name + ": track edge color")
            compare(track.radius, Theme.radius, name + ": track radius")
        }
    }

    function test_aLockedRowDims() {
        const h = createTemporaryObject(rowMaker, testCase.parent)
        verify(h)
        compare(h.first.opacity, 1, "enabled segments are full")
        h.row.enabled = false
        compare(h.first.opacity, 0.45, "a disabled picked segment dims")
        compare(h.second.opacity, 0.45, "and so does the other")
        h.row.enabled = true
        compare(h.second.opacity, 1, "enabled again")
    }

    function test_equalSharesFillTheRow() {
        const h = createTemporaryObject(rowMaker, testCase.parent)
        h.row.width = 300
        h.first.share = true
        h.second.share = true
        tryVerify(() => h.first.width > 100, 2000, "the shares fill the row")
        verify(Math.abs(h.first.width - h.second.width) < 0.5, "equal shares")
        verify(h.first.width + h.second.width + 6 <= 300 + 0.5, "inside the track")
    }

    function test_address_data() {
        return [
            { tag: "a plugin profile is dropped", from: "elm327://COM6?profile=plugin.example-sim.my2019", to: "elm327://COM6" },
            { tag: "other keys stay", from: "elm327://COM6?speed=500000&profile=obd2&session=03", to: "elm327://COM6?speed=500000&session=03" },
            { tag: "other keys stay on mock", from: "mock://?profile=obd2&did=0xF190", to: "mock://?did=0xF190" },
            { tag: "no profile", from: "mock://demo", to: "mock://demo" },
            { tag: "no profile, a query", from: "j2534://Vendor?speed=1", to: "j2534://Vendor?speed=1" },
            { tag: "empty", from: "", to: "" },
            { tag: "an empty query loses its question mark", from: "mock://?profile=obd2", to: "mock://" },
            { tag: "a key that only ends in profile", from: "mock://?subprofile=1", to: "mock://?subprofile=1" },
        ]
    }
    function test_address(data) {
        compare(SessionLabel.address(data.from), data.to)
    }

    readonly property var pluginNames: ({ "plugin.daily.base": "Daily driver extras", "vehicle.set": "Project car" })

    function test_reads_data() {
        return [
            { tag: "vehicle then plugin", profile: "plugin.daily.base", vehicle: "Project car", reads: "Project car · Daily driver extras" },
            { tag: "merged set named as the vehicle", profile: "plugin.daily.base", vehicle: "Daily driver extras", reads: "Daily driver extras" },
            { tag: "no vehicle", profile: "plugin.daily.base", vehicle: "", reads: "Daily driver extras" },
            { tag: "toString", profile: "toString", vehicle: "Project car", reads: "" },
            { tag: "constructor", profile: "constructor", vehicle: "", reads: "" },
            { tag: "__proto__", profile: "__proto__", vehicle: "", reads: "" },
            { tag: "built in", profile: "obd2", vehicle: "Project car", reads: "" },
            { tag: "unknown", profile: "plugin.gone.base", vehicle: "Project car", reads: "" },
            { tag: "none", profile: "", vehicle: "", reads: "" },
        ]
    }
    function test_reads(data) {
        compare(SessionLabel.reads(data.profile, pluginNames, data.vehicle), data.reads)
    }

    function test_aCutPercentEscapeStaysAsTyped() {
        compare(SessionLabel.decoded("%E0%A4%A"), "%E0%A4%A")
        compare(SessionLabel.decoded("a%20b"), "a b")
    }

    readonly property var beside: [{ baseDef: 7, baseRef: "id:23", baseTick: "7E8:4133:2.0:8", standing: 40, standingKey: "boost", name: "Boost", part: "Example import" }]
    function condition(key, when, enabled) {
        return { key: key, name: key, enabled: enabled !== false, when: when }
    }

    function test_carryOverPutsTheKeyFirst() {
        const doc = { havne_conditions: 1, conditions: [
            condition("one", { signal: ["id:23"], above: 10 }),
            condition("two", { any: [{ signal: ["id:12"], above: 1 }, { signal: ["id:23"], below: 2 }], notes: "kept" }),
            condition("three", { signal: ["id:12"], above: 1 })] }
        const r = ConditionBook.carryOver(doc, beside, r => true)
        compare(r.count, 2)
        compare(r.doc.conditions[0].when.signal, ["key:boost", "id:23"])
        compare(r.doc.conditions[1].when.any[1].signal, ["key:boost", "id:23"])
        compare(r.doc.conditions[1].when.any[0].signal, ["id:12"])
        compare(r.doc.conditions[1].when.notes, "kept", "a group keeps its other keys")
        compare(r.doc.conditions[2].when.signal, ["id:12"])
        compare(doc.conditions[0].when.signal, ["id:23"], "the argument is unchanged")
        const full = ["id:23", "key:a", "key:b", "key:c", "key:d", "key:e", "key:f", "key:g"]
        const capped = ConditionBook.carryOver({ havne_conditions: 1, conditions: [condition("c", { signal: full, above: 1 })] },
                                               beside, r => true)
        compare(capped.doc.conditions[0].when.signal.length, ConditionBook.maxRefs)
    }

    function test_anAlertWithNoSignalInTheSetIsMarked() {
        const has = r => r === "id:12"
        verify(ConditionBook.cantFire(condition("a", { signal: ["id:99"], above: 1 }), has))
        verify(!ConditionBook.cantFire(condition("b", { signal: ["id:99", "id:12"], above: 1 }), has))
        verify(!ConditionBook.cantFire(condition("c", { signal: ["id:99"], above: 1 }, false), has), "a disabled one")
        verify(ConditionBook.cantFire(condition("d", { all: [{ signal: ["id:12"], above: 1 }, { signal: ["id:99"], above: 1 }] }), has))
        verify(!ConditionBook.cantFire(condition("e", { any: [{ signal: ["id:12"], above: 1 }, { signal: ["id:99"], above: 1 }] }), has))
        verify(!ConditionBook.cantFire(condition("f", { link: "timeout" }), has), "no signal term")
    }

    function readsRow(props) {
        return Object.assign({ obd2: true, count: 0, own: 0, replacedNames: [], mine: false }, props)
    }

    function test_aRowSaysWhatItReads() {
        const page = createTemporaryObject(settingsMaker, testCase.parent)
        verify(page, "Settings loads")
        const reads = props => page.picksPart.rowReads(readsRow(props))
        compare(reads({ obd2: false, count: 1 }), "1 signal")
        compare(reads({ obd2: false, count: 3, mine: true }), "3 signals · yours")
        compare(reads({ obd2: false, count: 2, talks: true }), "2 signals · talks to modules")
        compare(reads({ own: 1 }), "obd2 + 1 signal")
        compare(reads({ own: 4, mine: true }), "obd2 + 4 signals · yours")
        compare(reads({ replacedNames: ["Boost"] }), "obd2, Boost replaced")
        compare(reads({ replacedNames: ["Boost", "RPM"] }), "obd2, Boost and RPM replaced")
        compare(reads({ replacedNames: ["Boost", "RPM", "Vehicle Speed"] }), "obd2, 3 signals replaced")
        compare(reads({ replacedNames: ["Boost"], own: 2, mine: true }), "obd2, Boost replaced, 2 more · yours")
        compare(reads({ replacedNames: ["Boost"], own: 1 }), "obd2, Boost replaced, 1 more")
        compare(reads({}), "obd2 + 0 signals", "a file that changes nothing")
        compare(reads({ replacedNames: ["Odd %2"], own: 3 }), "obd2, Odd %2 replaced, 3 more", "a name is no placeholder")
    }
}
