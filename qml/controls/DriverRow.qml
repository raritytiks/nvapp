import QtQuick
import QtQuick.Templates as T
import Nvapp.Backend

Rectangle {
    id: row
    required property var setting
    required property string profile
    readonly property bool global: profile === "global"
    readonly property bool own: { Profiles.revision; return !global && Profiles.isOwn(profile, setting.key) }
    readonly property bool editable: setting.available
    readonly property bool gpu: setting.key === "gpuAssignment"
    readonly property string reference: Profiles.reference(profile, setting.key)
    readonly property bool numeric: setting.type === "slider"
    readonly property var value: { Profiles.revision; return Profiles.value(profile, setting.key) }
    readonly property var inherited: { Profiles.revision; return Profiles.value("global", setting.key) }
    readonly property string help: {
        const description = (reference ? "Windows reference only. " : "") + (setting.reason || setting.text)
        if (setting.key !== "power" || !(Gpu.status.powerMizer >= 0)) return description
        const policy = ["Adaptive", "Prefer maximum performance", "Auto", "Prefer consistent performance"]
        return description + " NVML currently reports " + policy[Gpu.status.powerMizer] + "."
    }
    readonly property bool highlighted: hover.hovered || explain.checked || edit.checked || choice.popup.visible
    readonly property int split: Math.round(width * 0.495)
    readonly property int lineHeight: Math.max(49, title.implicitHeight + 18)
    objectName: "row-" + setting.key
    implicitHeight: lineHeight + details.implicitHeight
    color: highlighted ? Theme.tableHover : Theme.table
    onProfileChanged: { explain.checked = false; edit.checked = false }
    HoverHandler { id: hover }

    function display(v) {
        if (numeric) return v > 0 ? v + (setting.unit === "%" ? "" : " ") + setting.unit : setting.off
        const opt = (setting.options || []).find(o => o.value === v)
        return opt ? opt.label : ""
    }

    T.AbstractButton {
        id: explain
        objectName: "help-" + row.setting.key
        width: row.editable ? row.split - 8 : parent.width
        height: row.lineHeight
        checkable: true
        Accessible.name: row.setting.title
        Accessible.description: row.help
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        background: Item { FocusRing { target: explain; anchors.margins: 1; radius: 3 } }
        contentItem: Item {
            Label {
                id: title
                x: 16
                width: Math.min(implicitWidth, row.split - 54)
                anchors.verticalCenter: parent.verticalCenter
                text: row.setting.title
                color: Theme.dark ? "#e1e1e1" : Theme.text
                font.pixelSize: 14
            }
            Rectangle {
                x: title.x + title.width + 9
                anchors.verticalCenter: parent.verticalCenter
                visible: row.highlighted || explain.visualFocus
                color: explain.checked ? Theme.accent : Theme.tableValue
                width: 14; height: 14; radius: 7
                Label {
                    anchors.centerIn: parent
                    text: "i"
                    font { pixelSize: 11; weight: Font.Bold }
                    color: Theme.table
                }
            }
        }
    }

    Dropdown {
        id: choice
        objectName: "select-" + row.setting.key
        visible: row.editable && !row.numeric
        x: row.split
        width: row.width - x - 8
        height: row.lineHeight - 8
        y: 4
        flat: true
        emphasis: row.own
        options: !visible ? [] : row.global ? row.setting.options
                 : [{ value: "__global", label: "Global - " + row.display(row.inherited) }].concat(row.setting.options)
        value: row.global || row.own ? row.value : "__global"
        Accessible.name: row.setting.title
        Accessible.description: row.setting.text
        onPicked: v => {
            if (v === "__global") Profiles.reset(row.profile, row.setting.key)
            else Profiles.set(row.profile, row.setting.key, v)
        }
    }

    Label {
        id: source
        visible: !row.editable && !!row.reference
        anchors.right: parent.right
        anchors.rightMargin: 20
        y: (row.lineHeight - height) / 2
        text: "Windows"
        font.pixelSize: 12
        color: Theme.text3
    }
    Label {
        visible: !row.editable
        x: row.split
        y: (row.lineHeight - height) / 2
        width: row.width - x - (source.visible ? source.width + 32 : 20)
        text: row.gpu ? (row.global ? "" : "Global - ") + (Gpu.cards.length === 1 ? Gpu.cards[0] : "System default")
                       : row.reference || "Not available"
        color: row.gpu ? Theme.tableValue : Theme.text3
        wrapMode: Text.NoWrap
        elide: Text.ElideRight
    }
    T.AbstractButton {
        id: edit
        objectName: "edit-" + row.setting.key
        x: row.split
        width: row.width - x - 8
        height: row.lineHeight - 8
        y: 4
        visible: row.editable && row.numeric
        checkable: true
        Accessible.name: row.setting.title
        background: Item { FocusRing { target: edit; anchors.margins: 1; radius: 3 } }
        contentItem: Item {
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: (row.global || row.own ? "" : "Global - ") + row.display(row.value)
                color: row.own ? Theme.text : Theme.tableValue
                font.weight: row.own ? Font.DemiBold : Font.Normal
            }
            Icon {
                anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                name: "edit"; size: 18
                color: edit.checked ? Theme.accentText : Theme.tableValue
            }
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }

    Column {
        id: details
        x: 16; y: row.lineHeight
        width: row.width - 32
        spacing: 10
        bottomPadding: explain.checked || edit.checked ? 14 : 0
        Label {
            visible: explain.checked
            width: parent.width
            text: row.help
            font.pixelSize: Theme.small
            color: Theme.tableValue
            lineHeight: 1.2
        }
        Loader {
            active: edit.checked
            visible: active
            anchors.right: parent.right
            sourceComponent: Row {
                spacing: 6
                Action {
                    visible: !row.global
                    text: "Global"
                    enabled: row.own
                    onClicked: Profiles.reset(row.profile, row.setting.key)
                }
                Action {
                    text: row.setting.off
                    onClicked: Profiles.set(row.profile, row.setting.key, 0)
                }
                ValueSlider {
                    value: Math.max(row.value, from)
                    from: row.setting.from
                    to: row.setting.to
                    step: row.setting.step
                    unit: row.setting.unit
                    off: row.setting.off
                    Accessible.name: row.setting.title
                    onPicked: v => Profiles.set(row.profile, row.setting.key, v <= from ? 0 : Math.round(v))
                }
            }
        }
    }
    Rectangle { width: parent.width; height: 1; anchors.bottom: parent.bottom; color: Theme.tableLine }
}
