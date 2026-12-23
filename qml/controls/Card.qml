import QtQuick

Rectangle {
    default property alias content: inner.data
    property int padding: 20

    implicitHeight: inner.implicitHeight + 2 * padding
    radius: Theme.radius
    color: Theme.card
    border { width: 1; color: Theme.line }

    Column {
        id: inner
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: parent.padding }
        spacing: 0
    }
}
