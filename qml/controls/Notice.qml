import QtQuick

// A message with an optional action
Rectangle {
    id: root
    property string title
    property string text
    property string action
    property bool warning: false
    signal triggered()

    implicitHeight: Math.max(column.implicitHeight, 36) + 28
    radius: Theme.radius
    color: warning ? Theme.warningSoft : Theme.accentSoft

    Column {
        id: column
        anchors { left: parent.left; leftMargin: 18; verticalCenter: parent.verticalCenter
                  right: button.visible ? button.left : parent.right; rightMargin: 18 }
        spacing: 3
        Label { width: parent.width; visible: text; text: root.title; font.weight: Font.DemiBold }
        Label {
            width: parent.width
            visible: text
            text: root.text
            font.pixelSize: Theme.small
            color: Theme.dark ? Theme.text2 : Theme.text
            lineHeight: 1.15
        }
    }
    Action {
        id: button
        anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter }
        visible: root.action
        primary: !root.warning
        text: root.action
        onClicked: root.triggered()
    }
}
