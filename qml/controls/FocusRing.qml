import QtQuick

// Shown while a control has the focus from the keyboard
Rectangle {
    required property Item target

    anchors.fill: parent
    anchors.margins: -3
    radius: 11
    color: "transparent"
    border { width: 2; color: Theme.accent }
    visible: target.visualFocus
}
