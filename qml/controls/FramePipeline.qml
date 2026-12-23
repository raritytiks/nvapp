import QtQuick

// Frames on their way from the game to the display. Shows how many of them wait
// in front of the graphics card with the chosen low latency mode.
Item {
    id: root
    property string mode: "off"
    readonly property int queued: mode === "off" ? 3 : mode === "on" ? 1 : 0
    readonly property color frameColor: Theme.dark ? "#4f7a22" : "#9cc873"

    implicitHeight: 80

    component Station: Column {
        property string name
        property string iconName
        spacing: 8
        width: 92
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 52; height: 52; radius: 13
            color: Theme.raised
            Icon { anchors.centerIn: parent; name: iconName; size: 24; color: Theme.text }
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: name
            font.pixelSize: 12
            color: Theme.text2
        }
    }

    Row {
        id: row
        width: parent.width
        readonly property real track: (width - 3 * 92) / 2

        Station { name: "Game"; iconName: "game" }

        // The queue
        Item {
            width: row.track
            height: 80
            Rectangle { y: 25.5; x: 4; width: parent.width - 8; height: 1; color: Theme.line }
            Repeater {
                model: 3
                Rectangle {
                    required property int index
                    readonly property bool shown: index < root.queued
                    anchors.verticalCenter: parent.top
                    anchors.verticalCenterOffset: 26
                    // The first frame in the queue is next to the graphics card
                    x: shown ? parent.width - 30 - index * 26 : parent.width - 30
                    width: 18; height: 34; radius: 5
                    color: root.frameColor
                    border { width: 2; color: Theme.card }
                    opacity: shown ? 1 - index * 0.22 : 0
                    Behavior on x { NumberAnimation { duration: 320; easing.type: Easing.OutCubic } }
                    Behavior on opacity { NumberAnimation { duration: 220 } }
                }
            }
            Label {
                y: 60
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: 12
                color: Theme.text2
                text: root.queued === 3 ? "Several frames wait"
                    : root.queued === 1 ? "One frame waits at most" : "No frame waits"
            }
        }

        Station { name: "Graphics card"; iconName: "driver" }

        Item {
            width: row.track
            height: 80
            Rectangle { y: 25.5; x: 4; width: parent.width - 8; height: 1; color: Theme.line }
            Rectangle {
                anchors { horizontalCenter: parent.horizontalCenter; verticalCenter: parent.top
                          verticalCenterOffset: 26 }
                width: 34; height: 34; radius: 7
                color: Theme.accent
                border { width: 2; color: Theme.card }
            }
        }

        Station { name: "Display"; iconName: "display" }
    }
}
