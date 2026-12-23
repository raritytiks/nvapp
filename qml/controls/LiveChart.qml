import QtQuick
import Nvapp

// One value over the last two minutes, with the value under the pointer
Card {
    id: root
    property string title
    property string unit
    property var values: []
    property real maximum: 100
    property int decimals: 0
    property real reference: 0        // dashed line, 0 for none
    property string referenceName
    readonly property int seconds: 120

    function format(v) { return v.toFixed(decimals) + (unit === "%" || unit === "°C" ? "" : " ") + unit }

    padding: 18

    Item {
        width: parent.width
        height: 26
        Label { text: root.title; color: Theme.text2; font.pixelSize: Theme.small
                anchors.verticalCenter: parent.verticalCenter }
        Label {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: root.values.length ? root.format(root.values[root.values.length - 1]) : "–"
            font { pixelSize: 20; weight: Font.DemiBold }
        }
    }
    Item {
        width: parent.width
        height: 128

        TrendChart {
            id: chart
            anchors { fill: parent; topMargin: 20; bottomMargin: 18 }
            values: root.values
            capacity: root.seconds
            maximum: root.maximum
            reference: root.reference
            lineColor: Theme.series
            gridColor: Theme.line
            surfaceColor: Theme.card
            referenceColor: Theme.text2
        }
        Label {
            y: 4
            text: root.format(root.maximum)
            font.pixelSize: 11
            color: Theme.text3
        }
        Label {
            visible: root.reference > 0
            anchors.right: parent.right
            y: chart.y + chart.height * (1 - root.reference / root.maximum) - height - 1
            text: root.referenceName + " " + root.format(root.reference)
            font.pixelSize: 11
            color: Theme.text2
        }
        Label { anchors.bottom: parent.bottom; text: "2 min ago"; font.pixelSize: 11; color: Theme.text3 }
        Label { anchors { bottom: parent.bottom; right: parent.right }
                text: "Now"; font.pixelSize: 11; color: Theme.text3 }

        HoverHandler { id: pointer }
        Item {
            readonly property int index: Math.round(pointer.point.position.x / chart.width
                                                    * (root.seconds - 1)) - (root.seconds - root.values.length)
            readonly property real value: root.values[index] ?? -1
            visible: pointer.hovered && index >= 0 && index < root.values.length
            x: (index + root.seconds - root.values.length) / (root.seconds - 1) * chart.width
            y: chart.y
            height: chart.height
            Rectangle { width: 1; height: parent.height; color: Theme.text3 }
            Rectangle {
                x: -5
                y: chart.height * (1 - Math.min(parent.value / root.maximum, 1)) - 5
                width: 10; height: 10; radius: 5
                color: Theme.series
                border { width: 2; color: Theme.card }
            }
            Rectangle {
                x: parent.x > chart.width / 2 ? -width - 10 : 10
                y: 2
                width: tip.implicitWidth + 18
                height: 26
                radius: 6
                color: Theme.popup
                border { width: 1; color: Theme.line }
                Label {
                    id: tip
                    anchors.centerIn: parent
                    wrapMode: Text.NoWrap
                    font.pixelSize: 12
                    text: root.format(parent.parent.value) + ", "
                          + (root.values.length - 1 - parent.parent.index) + " s ago"
                }
            }
        }
    }
}
