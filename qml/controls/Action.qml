import QtQuick
import QtQuick.Templates as T

T.Button {
    id: control
    property bool primary: false
    property bool quiet: false
    property string iconName

    implicitWidth: row.implicitWidth + (text ? 32 : 18)
    implicitHeight: 36
    hoverEnabled: true
    opacity: enabled ? 1 : 0.45
    Accessible.name: text || T.ToolTip.text

    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 8
            Icon {
                visible: control.iconName
                anchors.verticalCenter: parent.verticalCenter
                name: control.iconName
                size: 18
                color: label.color
            }
            Label {
                id: label
                visible: control.text
                anchors.verticalCenter: parent.verticalCenter
                text: control.text
                wrapMode: Text.NoWrap
                font.weight: Font.Medium
                color: control.primary ? Theme.accentInk : Theme.text
            }
        }
    }
    background: Rectangle {
        radius: 8
        color: control.primary ? (control.hovered ? Theme.accentHover : Theme.accent)
             : control.down ? Theme.pressed
             : control.hovered ? Theme.raised
             : control.quiet ? "transparent" : Theme.card
        border { width: control.primary || control.quiet ? 0 : 1; color: Theme.line }
        FocusRing { target: control }
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
}
