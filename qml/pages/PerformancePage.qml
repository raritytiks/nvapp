import QtQuick
import Nvapp.Backend

Page {
    id: page

    // Values that were changed but not applied yet
    property var pending: ({})
    property bool atStart: false
    property string message
    property bool failed: false
    readonly property bool dirty: Object.keys(pending).length > 0
    readonly property var tuning: Gpu.tuning

    function shown(key) { return pending[key] ?? tuning[key].value }
    function change(key, value) {
        const next = Object.assign({}, pending)
        if (value === tuning[key].value) delete next[key]
        else next[key] = value
        pending = next
        message = ""
    }

    Connections {
        target: Gpu
        function onApplied(ok, text) {
            page.failed = !ok
            page.message = ok ? "Applied." : text
            if (ok) page.pending = {}
        }
    }

    Label { text: "Performance"; font { pixelSize: Theme.title; weight: Font.DemiBold; letterSpacing: -0.4 } }

    Notice {
        width: parent.width
        visible: !Gpu.available
        warning: true
        title: "No NVIDIA graphics card"
        text: Gpu.error
    }

    Grid {
        visible: Gpu.available
        width: parent.width
        columns: width > 760 ? 3 : 2
        spacing: 14
        readonly property real cell: (width - spacing * (columns - 1)) / columns
        LiveChart { width: parent.cell; title: "Load"; unit: "%"; values: Gpu.history.load ?? [] }
        LiveChart { width: parent.cell; title: "Temperature"; unit: "°C"; values: Gpu.history.temperature ?? []
                    reference: page.tuning.temperature?.available ? page.tuning.temperature.value : 0
                    referenceName: "Target" }
        LiveChart { width: parent.cell; title: "Power"; unit: "W"; values: Gpu.history.power ?? []
                    maximum: Math.max(100, Math.ceil((Gpu.status.powerLimit * 1.1) / 50) * 50)
                    reference: Gpu.status.powerLimit ?? 0; referenceName: "Limit" }
        LiveChart { width: parent.cell; title: "Core clock"; unit: "MHz"; values: Gpu.history.coreClock ?? []
                    maximum: Math.ceil(Gpu.info.maxCoreClock / 500) * 500 }
        LiveChart { width: parent.cell; title: "Video memory"; unit: "GB"; decimals: 1; values: Gpu.history.memory ?? []
                    maximum: Math.max(1, Math.round(Gpu.status.memoryTotal)) }
        LiveChart { width: parent.cell; title: "Fan"; unit: "%"; values: Gpu.history.fan ?? [] }
    }

    Item {
        visible: Gpu.available
        width: parent.width
        height: 46
        Label { anchors.bottom: parent.bottom; text: "Tuning"; font { pixelSize: 17; weight: Font.DemiBold } }
    }

    Card {
        visible: Gpu.available
        width: parent.width
        padding: 0

        component Tune: Item {
            id: tune
            property string key
            property string title
            property string text
            property string unit
            property bool signed: false
            readonly property var data_: page.tuning[key]
            visible: data_ !== undefined && data_.available
            x: 20
            width: parent.width - 40
            height: visible ? Math.max(words.implicitHeight, 44) + 28 : 0
            Column {
                id: words
                anchors { left: parent.left; right: slider.left; rightMargin: 28; verticalCenter: parent.verticalCenter }
                spacing: 3
                Label { width: parent.width; text: tune.title; font.weight: Font.DemiBold }
                Label { width: parent.width; text: tune.text; font.pixelSize: Theme.small; color: Theme.text2
                        lineHeight: 1.15 }
            }
            ValueSlider {
                id: slider
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                from: tune.data_?.from ?? 0
                to: tune.data_?.to ?? 1
                step: tune.unit === "MHz" ? 5 : 1
                unit: tune.unit
                signed: tune.signed
                value: tune.visible ? page.shown(tune.key) : 0
                Accessible.name: tune.title
                onPicked: v => page.change(tune.key, Math.round(v))
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
        }

        Tune { key: "power"; title: "Power limit"; unit: "W"
               text: "The most the card may draw. Less makes it cooler and quieter and costs little speed." }
        Tune { key: "temperature"; title: "Temperature target"; unit: "°C"
               text: "Above this the card lowers its clocks." }
        Tune { key: "core"; title: "Core clock"; unit: "MHz"; signed: true
               text: "Added to the clocks of the card. Raise it in small steps: too much crashes games or the desktop." }
        Tune { key: "memory"; title: "Memory clock"; unit: "MHz"; signed: true
               text: "Too much makes games slower before it crashes them, because errors are corrected." }

        Item {
            x: 20
            width: parent.width - 40
            height: 78
            visible: page.tuning.fan !== undefined && page.tuning.fan.available
            readonly property int fan: visible ? page.shown("fan") : -1
            Column {
                anchors { left: parent.left; right: fanControls.left; rightMargin: 28; verticalCenter: parent.verticalCenter }
                spacing: 3
                Label { width: parent.width; text: "Fan"; font.weight: Font.DemiBold }
                Label { width: parent.width; font.pixelSize: Theme.small; color: Theme.text2
                        text: parent.parent.fan < 0 ? "The card controls its fans."
                              : "Fixed speed. The fans no longer speed up when the card gets hot." }
            }
            Row {
                id: fanControls
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: 14
                ValueSlider {
                    visible: parent.parent.fan >= 0
                    from: page.tuning.fan?.from ?? 0
                    to: page.tuning.fan?.to ?? 100
                    unit: "%"
                    value: Math.max(parent.parent.fan, from)
                    onPicked: v => page.change("fan", Math.round(v))
                }
                Segments {
                    options: [{ value: true, label: "Automatic" }, { value: false, label: "Fixed" }]
                    value: parent.parent.fan < 0
                    onPicked: v => page.change("fan", v ? -1 : Math.max(50, page.tuning.fan.from))
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
        }

        Item {
            x: 20
            width: parent.width - 40
            height: 72
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 12
                Toggle { id: startToggle; checked: page.atStart; Accessible.name: "Apply at every start"
                         onToggled: page.atStart = checked }
                Label { anchors.verticalCenter: parent.verticalCenter; text: "Apply at every start" }
            }
            Row {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: 8
                Action {
                    text: "Default values"
                    enabled: !Gpu.applying
                    onClicked: {
                        const next = {}
                        for (const key of ["power", "core", "memory", "fan"]) {
                            const t = page.tuning[key]
                            if (t?.available && t.value !== t.default) next[key] = t.default
                        }
                        page.pending = next
                        page.failed = false
                        page.message = Object.keys(next).length ? "" : "These are the default values already."
                    }
                }
                Action {
                    primary: true
                    enabled: (page.dirty || page.atStart) && !Gpu.applying
                    text: Gpu.applying ? "Waiting for password" : "Apply"
                    onClicked: {
                        const values = {}
                        for (const key of ["power", "temperature", "core", "memory", "fan"])
                            if (key in page.pending || (page.atStart && page.tuning[key].available))
                                values[key] = page.shown(key)
                        Gpu.apply(values, page.atStart)
                    }
                }
            }
        }
    }
    Label {
        visible: page.message
        width: parent.width
        text: page.message
        color: page.failed ? Theme.critical : Theme.accentText
        font.weight: Font.Medium
    }
    Label {
        visible: Gpu.available
        width: parent.width
        text: "Changes ask for your password, because they affect the whole computer. Without \"Apply at every start\" they "
              + "last until the next restart."
        font.pixelSize: Theme.small
        color: Theme.text2
    }
}
