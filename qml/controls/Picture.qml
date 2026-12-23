import QtQuick
import Nvapp

// A picture with round corners, or the first letter of the name without one
Item {
    id: root
    property url source
    property string name
    property int radius: 8
    default property alias overlay: over.data

    Rectangle {
        anchors.fill: parent
        visible: image.empty
        radius: root.radius
        color: Theme.raised
        Label {
            anchors.centerIn: parent
            text: root.name.charAt(0).toUpperCase()
            font { pixelSize: Math.max(12, Math.min(root.height * 0.36, 44)); weight: Font.DemiBold }
            color: Theme.text3
        }
    }
    RoundedImage {
        id: image
        anchors.fill: parent
        source: root.source
        radius: root.radius
    }
    Item { id: over; anchors.fill: parent }
}
