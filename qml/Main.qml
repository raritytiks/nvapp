import QtQuick
import QtCore
import QtQuick.Templates as T
import Nvapp.Backend

Window {
    id: window
    property string page: "home"
    property alias profile: graphics.profile

    width: 1240
    height: 820
    minimumWidth: 980
    minimumHeight: 620
    visible: true
    title: "nvapp"
    color: Theme.window

    Settings {
        id: saved
        property string theme: "system"
        property alias width: window.width
        property alias height: window.height
        Component.onCompleted: Theme.choice = theme
    }

    // Nothing is measured while nobody looks
    readonly property bool shown: visibility !== Window.Minimized && visibility !== Window.Hidden
    onShownChanged: { Gpu.active = shown; Games.active = shown }

    function openProfile(id) {
        graphics.profile = graphics.entries.some(e => e.id === id) ? id : "global"
        page = "graphics"
    }

    Rectangle {
        id: sidebar
        width: 216
        height: parent.height
        color: Theme.sidebar
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.line }

        Row {
            x: 22; y: 24
            spacing: 11
            Image {
                width: 30; height: 30
                sourceSize: Qt.size(60, 60)
                source: "qrc:/nvapp/icon.svg"
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: "nvapp"
                font { pixelSize: 17; weight: Font.DemiBold; letterSpacing: -0.2 }
            }
        }

        component Entry: T.AbstractButton {
            id: entry
            property string name
            property string iconName
            readonly property bool current: window.page === name
            width: sidebar.width - 28
            height: 42
            hoverEnabled: true
            Accessible.role: Accessible.PageTab
            Accessible.name: text
            onClicked: window.page = name
            background: Rectangle {
                radius: 9
                color: entry.current ? Theme.accentSoft : entry.hovered ? Theme.raised : "transparent"
                FocusRing { target: entry }
            }
            contentItem: Item {
                Icon { x: 11; anchors.verticalCenter: parent.verticalCenter; name: entry.iconName; size: 20
                       color: entry.current ? Theme.accentText : Theme.text2 }
                Label { x: 43; anchors.verticalCenter: parent.verticalCenter; text: entry.text
                        color: entry.current ? Theme.text : Theme.text2
                        font.weight: entry.current ? Font.DemiBold : Font.Medium }
                Rectangle {
                    visible: entry.name === "driver" && Driver.updateAvailable
                    anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                    width: 8; height: 8; radius: 4
                    color: Theme.accent
                }
            }
        }
        Column {
            x: 14; y: 84
            spacing: 4
            Entry { name: "home"; text: "Home"; iconName: "home" }
            Entry { name: "graphics"; text: "Graphics"; iconName: "graphics" }
            Entry { name: "display"; text: "Display"; iconName: "display" }
            Entry { name: "performance"; text: "Performance"; iconName: "performance" }
            Entry { name: "driver"; text: "Driver"; iconName: "driver" }
        }
        Entry {
            x: 14
            anchors { bottom: parent.bottom; bottomMargin: 16 }
            name: "settings"; text: "Settings"; iconName: "settings"
        }
    }

    Item {
        anchors { left: sidebar.right; right: parent.right; top: parent.top; bottom: parent.bottom }
        HomePage { anchors.fill: parent; visible: window.page === "home"
                   onProfileRequested: id => window.openProfile(id) }
        GraphicsPage { id: graphics; anchors.fill: parent; visible: window.page === "graphics" }
        DisplayPage { anchors.fill: parent; visible: window.page === "display" }
        PerformancePage { anchors.fill: parent; visible: window.page === "performance" }
        DriverPage { anchors.fill: parent; visible: window.page === "driver" }
        SettingsPage { anchors.fill: parent; visible: window.page === "settings"
                       onThemePicked: choice => { Theme.choice = choice; saved.theme = choice } }
    }
}
