import QtQuick
import QtQuick.Templates as T

T.TextField {
    id: control
    implicitHeight: 36
    leftPadding: 36
    rightPadding: 12
    verticalAlignment: TextInput.AlignVCenter
    color: Theme.text
    font { family: Application.font.family; pixelSize: Theme.body }
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentInk
    placeholderTextColor: Theme.text3
    Accessible.name: placeholderText

    background: Rectangle {
        radius: 8
        color: Theme.raised
        border { width: control.activeFocus ? 2 : 0; color: Theme.accent }
        Icon { x: 10; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 18 }
        Label {
            x: control.leftPadding
            anchors.verticalCenter: parent.verticalCenter
            visible: !control.text
            text: control.placeholderText
            color: Theme.text3
        }
    }
}
