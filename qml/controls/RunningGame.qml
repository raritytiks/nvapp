import QtQuick
import Nvapp

// Frame rate and latency of a game that runs
Card {
    id: root
    required property var game
    signal opened()

    readonly property real worst: Math.max(...game.history, 1000 / Math.max(game.fps, 1) * 2)
    readonly property var modes: ["Latency not changed", "One frame queued at most", "Reflex by nvapp",
                                  "Reflex by the game"]

    component Figure: Column {
        property string value
        property string name
        spacing: 2
        Label { text: value; font { pixelSize: 20; weight: Font.DemiBold } wrapMode: Text.NoWrap }
        Label { text: name; font.pixelSize: 12; color: Theme.text2; wrapMode: Text.NoWrap }
    }

    Item {
        width: parent.width
        height: 78

        Row {
            id: left
            spacing: 34
            anchors.verticalCenter: parent.verticalCenter
            Column {
                width: 190
                spacing: 4
                Label { width: parent.width; text: root.game.name; elide: Text.ElideRight
                        wrapMode: Text.NoWrap; font { pixelSize: 17; weight: Font.DemiBold } }
                Label { text: "Running at " + root.game.width + " × " + root.game.height
                        font.pixelSize: Theme.small; color: Theme.text2 }
                Label { text: root.modes[root.game.mode]; font.pixelSize: Theme.small
                        color: root.game.mode ? Theme.accentText : Theme.text2 }
            }
            Figure { anchors.verticalCenter: parent.verticalCenter
                     value: Math.round(root.game.fps) + " FPS"
                     name: root.game.limit ? "Limit " + root.game.limit : "Average" }
            Figure { anchors.verticalCenter: parent.verticalCenter
                     value: Math.round(root.game.lowFps) + " FPS"; name: "Slowest 1%" }
            Figure { anchors.verticalCenter: parent.verticalCenter
                     visible: root.game.latency > 0
                     value: root.game.latency.toFixed(1) + " ms"; name: "Render latency" }
        }
        Item {
            anchors { left: left.right; leftMargin: 34; right: settings.left; rightMargin: 24
                      top: parent.top; bottom: parent.bottom }
            visible: width > 120
            TrendChart {
                anchors { fill: parent; bottomMargin: 18 }
                values: root.game.history
                capacity: 120
                maximum: root.worst
                gridLines: 1
                lineColor: Theme.series
                gridColor: Theme.line
                surfaceColor: Theme.card
            }
            Label { anchors.bottom: parent.bottom; text: "Time per frame, last 120 frames"
                    font.pixelSize: 11; color: Theme.text3 }
        }
        Action {
            id: settings
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: "Settings"
            onClicked: root.opened()
        }
    }
}
