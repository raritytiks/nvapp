import QtQuick
import QtQuick.Templates as T

// A page that scrolls
Flickable {
    id: root
    default property alias content: column.data
    property alias spacing: column.spacing
    property int maximumWidth: 1040

    contentHeight: column.implicitHeight + 64
    boundsBehavior: Flickable.StopAtBounds
    clip: true

    Column {
        id: column
        x: 32
        y: 32
        width: Math.min(root.width - 64, root.maximumWidth)
        spacing: 16
    }

    T.ScrollBar.vertical: T.ScrollBar {
        id: bar
        width: 10
        padding: 2
        visible: size < 1
        contentItem: Rectangle {
            radius: 3
            color: Theme.text3
            opacity: bar.pressed ? 0.8 : bar.hovered ? 0.6 : 0.3
        }
    }
}
