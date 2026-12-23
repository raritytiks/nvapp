import QtQuick
import QtQuick.Templates as T

// A slider with its value beside it. "off" is the word for the lowest value.
Row {
    id: root
    property real value
    property real from
    property real to
    property real step: 1
    property string unit
    property string off
    property bool signed: false
    // Emitted while dragging, and once more when the slider is let go
    signal moved(real value)
    signal picked(real value)

    readonly property real shown: slider.pressed ? slider.value : value

    spacing: 14
    opacity: enabled ? 1 : 0.45

    T.Slider {
        id: slider
        width: 190
        height: 36
        from: root.from
        to: root.to
        stepSize: root.step
        snapMode: T.Slider.SnapAlways
        value: root.value
        Accessible.name: root.Accessible.name
        onMoved: root.moved(value)
        onPressedChanged: if (!pressed && value !== root.value) root.picked(value)
        Keys.onReleased: if (value !== root.value) root.picked(value)
        // Dragging breaks the binding on the value
        Connections {
            target: root
            function onValueChanged() { slider.value = root.value }
        }
        background: Rectangle {
            y: (slider.height - height) / 2
            width: slider.width
            height: 4
            radius: 2
            color: Theme.pressed
            Rectangle {
                // An offset grows from zero, everything else from the left
                readonly property real zero: root.signed
                    ? slider.width * -slider.from / (slider.to - slider.from) : 0
                readonly property real at: slider.width * slider.visualPosition
                x: Math.min(zero, at)
                width: Math.abs(at - zero)
                height: parent.height
                radius: 2
                color: Theme.accent
            }
        }
        handle: Rectangle {
            x: slider.visualPosition * (slider.width - width)
            y: (slider.height - height) / 2
            width: 18; height: 18; radius: 9
            color: slider.pressed || slider.hovered ? Theme.accentHover : Theme.accent
            border { width: 3; color: Theme.card }
            FocusRing { target: slider; radius: 12 }
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }
    T.TextField {
        id: field
        readonly property string word: root.off && root.shown <= root.from ? root.off
              : (root.signed && root.shown > 0 ? "+" : "") + Math.round(root.shown)
                + (root.unit === "%" || root.unit === "°C" ? "" : " ") + root.unit
        width: 82
        height: 32
        anchors.verticalCenter: parent.verticalCenter
        horizontalAlignment: TextInput.AlignHCenter
        verticalAlignment: TextInput.AlignVCenter
        color: Theme.text
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentInk
        font { family: Application.font.family; pixelSize: Theme.body; weight: Font.Medium; features: { "tnum": 1 } }
        hoverEnabled: true
        selectByMouse: true
        Accessible.name: root.Accessible.name + ", value"
        text: word

        // Only the number while typing, with the unit again afterwards
        onActiveFocusChanged: {
            if (activeFocus) { text = root.off && root.value <= root.from ? "" : Math.round(root.value); selectAll() }
            else text = Qt.binding(() => word)
        }
        onAccepted: {
            const typed = parseInt(text)
            const next = isNaN(typed) ? (root.off ? root.from : root.value)
                                      : Math.max(root.from, Math.min(typed, root.to))
            focus = false
            if (next !== root.value) root.picked(next)
        }
        Keys.onEscapePressed: focus = false
        background: Rectangle {
            radius: 7
            color: field.activeFocus || field.hovered ? Theme.pressed : Theme.raised
            border { width: field.activeFocus ? 2 : 0; color: Theme.accent }
        }
    }
}
