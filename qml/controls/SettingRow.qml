import QtQuick
import Nvapp.Backend

// One setting of the catalog, for all games or for one of them
Item {
    id: root
    required property var setting
    required property string profile
    property bool last: false

    readonly property bool global: profile === "global"
    readonly property var value: { Profiles.revision; return Profiles.value(profile, setting.key) }
    readonly property bool own: { Profiles.revision; return !global && Profiles.isOwn(profile, setting.key) }
    readonly property var chosen: (setting.options || []).find(o => o.value === value)
    readonly property bool compact: setting.type === "choice"
                                    && setting.options.reduce((n, o) => n + o.label.length + 4, 0) <= 34

    implicitHeight: Math.max(texts.implicitHeight, 44) + 32

    Column {
        id: texts
        anchors { left: parent.left; right: controls.left; rightMargin: 28
                  verticalCenter: parent.verticalCenter }
        spacing: 3
        Row {
            spacing: 8
            Label {
                text: root.setting.title
                font.weight: Font.DemiBold
                color: root.setting.available ? Theme.text : Theme.text2
            }
            Rectangle {
                visible: root.own
                anchors.verticalCenter: parent.verticalCenter
                width: ownText.implicitWidth + 14
                height: 19
                radius: 5
                color: Theme.accentSoft
                Label {
                    id: ownText
                    anchors.centerIn: parent
                    text: "This game"
                    font { pixelSize: 11; weight: Font.Medium }
                    color: Theme.accentText
                }
            }
        }
        Label {
            width: parent.width
            text: root.setting.text
            font.pixelSize: Theme.small
            color: Theme.text2
            lineHeight: 1.15
        }
        Label {
            width: parent.width
            visible: !root.setting.available
            text: root.setting.reason
            font.pixelSize: Theme.small
            color: Theme.warning
        }
    }

    Row {
        id: controls
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        spacing: 6

        Action {
            anchors.verticalCenter: parent.verticalCenter
            visible: !root.global
            opacity: root.own ? 1 : 0
            enabled: root.own
            quiet: true
            iconName: "reset"
            Accessible.name: "Use the setting for all games"
            onClicked: Profiles.reset(root.profile, root.setting.key)
        }
        Loader {
            anchors.verticalCenter: parent.verticalCenter
            enabled: root.setting.available
            sourceComponent: root.setting.type === "slider" ? slider : root.compact ? segments : dropdown
        }
    }

    Component {
        id: segments
        Segments {
            options: root.setting.options
            value: root.value
            onPicked: v => Profiles.set(root.profile, root.setting.key, v)
        }
    }
    Component {
        id: dropdown
        Dropdown {
            width: 210
            options: root.setting.options
            value: root.value
            Accessible.name: root.setting.title
            onPicked: v => Profiles.set(root.profile, root.setting.key, v)
        }
    }
    Component {
        id: slider
        ValueSlider {
            // The left end of the slider stands for "off", which is saved as 0
            value: Math.max(root.value, from)
            from: root.setting.from
            to: root.setting.to
            step: root.setting.step
            unit: root.setting.unit
            off: root.setting.off
            Accessible.name: root.setting.title
            onPicked: v => Profiles.set(root.profile, root.setting.key, v <= from ? 0 : Math.round(v))
        }
    }

    Rectangle {
        visible: !root.last
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 1
        color: Theme.line
    }
}
