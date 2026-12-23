import QtQuick
import QtQuick.Templates as T

// options: [{value, label, text}]
T.ComboBox {
    id: control
    property var options: []
    property var value
    property bool emphasis: false
    signal picked(var value)

    readonly property int at: options.findIndex(o => o.value === value)

    implicitWidth: 200
    implicitHeight: 36
    hoverEnabled: true
    opacity: enabled ? 1 : 0.45
    model: options
    currentIndex: at
    displayText: at >= 0 ? options[at].label : ""
    onActivated: index => { if (options[index].value !== value) picked(options[index].value) }

    contentItem: Label {
        leftPadding: control.flat ? 0 : 12
        font.weight: control.emphasis ? Font.DemiBold : Font.Normal
        color: control.flat && !control.emphasis ? Theme.tableValue : Theme.text
        rightPadding: 32
        text: control.displayText
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        wrapMode: Text.NoWrap
    }
    indicator: Icon {
        x: control.width - width - 10
        y: (control.height - height) / 2
        name: control.flat ? "down" : "chevron"
        color: control.flat ? Theme.tableValue : Theme.text2
        size: 18
    }
    background: Rectangle {
        radius: 8
        color: control.flat ? "transparent" : control.hovered || control.popup.visible ? Theme.pressed : Theme.raised
        FocusRing { target: control }
    }
    delegate: T.ItemDelegate {
        id: item
        required property var modelData
        required property int index
        readonly property bool current: index === control.at
        width: ListView.view.width
        height: column.implicitHeight + 18
        highlighted: control.highlightedIndex === index
        background: Rectangle {
            radius: 7
            color: item.highlighted ? Theme.raised : "transparent"
        }
        contentItem: Item {
            Column {
                id: column
                anchors { left: parent.left; right: tick.left; verticalCenter: parent.verticalCenter
                          leftMargin: 10; rightMargin: 8 }
                spacing: 1
                Label { width: parent.width; text: item.modelData.label }
                Label {
                    width: parent.width
                    visible: text
                    text: item.modelData.text || ""
                    font.pixelSize: 12
                    color: Theme.text2
                }
            }
            Icon {
                id: tick
                anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                opacity: item.current ? 1 : 0
                name: "check"
                size: 18
                color: Theme.accentText
            }
        }
    }
    popup: T.Popup {
        readonly property bool detailed: control.options.some(o => o.text)
        margins: 8
        y: control.height + 4
        width: Math.max(control.width, detailed ? 320 : 0)
        x: control.width - width
        height: Math.min(list.contentHeight + 12, 420, control.Window.height - 16)
        padding: 6
        contentItem: ListView {
            id: list
            clip: true
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
        }
        background: Rectangle {
            radius: 11
            color: Theme.popup
            border { width: 1; color: Theme.line }
        }
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
}
