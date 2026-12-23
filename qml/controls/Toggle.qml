import QtQuick
import QtQuick.Templates as T

T.Switch {
    id: control
    implicitWidth: 44
    implicitHeight: 26
    opacity: enabled ? 1 : 0.45

    indicator: Rectangle {
        width: 44; height: 26; radius: 13
        color: control.checked ? Theme.accent : Theme.pressed
        border { width: control.checked ? 0 : 1; color: Theme.text3 }
        Behavior on color { ColorAnimation { duration: 120 } }
        Rectangle {
            x: control.checked ? 21 : 3
            y: 3
            width: 20; height: 20; radius: 10
            color: control.checked ? Theme.accentInk : Theme.text2
            Behavior on x { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        }
        FocusRing { target: control; radius: 16 }
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
}
