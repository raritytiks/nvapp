import QtQuick
import QtQuick.Templates as T
import Nvapp.Backend

T.AbstractButton {
    id: root
    required property var game
    signal opened()

    readonly property int changes: { Profiles.revision; return Profiles.ownCount(game.id) }

    width: 128
    height: 192 + 48
    hoverEnabled: true
    Accessible.name: game.name
    onClicked: opened()

    contentItem: Item {
        Picture {
            id: cover
            width: parent.width
            height: 192
            source: root.game.cover
            name: root.game.name
            radius: 10
            Rectangle {
                anchors.fill: parent
                radius: 10
                color: "transparent"
                border { width: root.hovered || root.visualFocus ? 2 : 1
                         color: root.hovered || root.visualFocus ? Theme.accent : Theme.line }
            }
        }
        Label {
            anchors { top: cover.bottom; topMargin: 8; left: parent.left; right: parent.right }
            text: root.game.name
            font { pixelSize: Theme.small; weight: Font.Medium }
            elide: Text.ElideRight
            wrapMode: Text.NoWrap
        }
        Label {
            anchors { bottom: parent.bottom; left: parent.left }
            visible: root.changes > 0
            text: root.changes === 1 ? "1 own setting" : root.changes + " own settings"
            font.pixelSize: 12
            color: Theme.accentText
        }
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
}
