import QtQuick
import QtQuick.Templates as T

// One of a few options, all visible. options: [{value, label}]
Rectangle {
    id: root
    property var options: []
    property var value
    signal picked(var value)

    implicitWidth: row.implicitWidth + 6
    implicitHeight: 36
    radius: 9
    color: Theme.raised
    opacity: enabled ? 1 : 0.45

    Row {
        id: row
        x: 3; y: 3
        Repeater {
            model: root.options
            T.AbstractButton {
                id: segment
                required property var modelData
                readonly property bool current: modelData.value === root.value
                width: caption.implicitWidth + 24
                height: 30
                hoverEnabled: true
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.label
                Accessible.checked: current
                onClicked: if (!current) root.picked(modelData.value)

                background: Rectangle {
                    radius: 7
                    color: segment.current ? Theme.accent
                                           : segment.hovered ? Theme.pressed : "transparent"
                    Behavior on color { ColorAnimation { duration: 100 } }
                    FocusRing { target: segment; radius: 9 }
                }
                contentItem: Item {
                    Label {
                        id: caption
                        anchors.centerIn: parent
                        text: segment.modelData.label
                        wrapMode: Text.NoWrap
                        font { pixelSize: Theme.small; weight: Font.Medium }
                        color: segment.current ? Theme.accentInk : Theme.text
                    }
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }
        }
    }
}
