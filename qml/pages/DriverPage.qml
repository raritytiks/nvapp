import QtQuick
import Nvapp.Backend

Page {
    id: page
    maximumWidth: 900

    Label { text: "Driver"; font { pixelSize: Theme.title; weight: Font.DemiBold; letterSpacing: -0.4 } }

    Card {
        width: parent.width
        Item {
            width: parent.width
            height: 64
            Column {
                anchors { left: parent.left; right: update.left; rightMargin: 20; verticalCenter: parent.verticalCenter }
                spacing: 4
                Label { text: Driver.version ? "Version " + Driver.version : "Not installed"
                        font { pixelSize: 20; weight: Font.DemiBold } }
                Label {
                    width: parent.width
                    text: Driver.updateAvailable ? "Version " + Driver.offered + " is ready in your package sources."
                        : Driver.offered ? "This is the newest version in your package sources."
                                         : "Updates come from your distribution."
                    color: Driver.updateAvailable ? Theme.accentText : Theme.text2
                }
            }
            Action {
                id: update
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                visible: Driver.canOpenUpdates
                primary: Driver.updateAvailable
                iconName: "external"
                text: "Open updates"
                onClicked: Driver.openUpdates()
            }
        }
    }

    Card {
        width: parent.width
        visible: Gpu.available
        Grid {
            width: parent.width
            columns: 3
            rowSpacing: 18
            Repeater {
                model: [
                    ["Graphics card", Gpu.info.name], ["Kernel module", Driver.module], ["Kernel", Driver.kernel],
                    ["VBIOS", Gpu.info.vbios],
                    ["Connection", !Gpu.available ? "" : Gpu.status.pcie
                                   + (Gpu.info.maxPcie === Gpu.status.pcie ? "" : " of " + Gpu.info.maxPcie)],
                    ["Resizable BAR", !Gpu.available ? "" : Gpu.info.resizableBar ? "On" : "Off"],
                ]
                Column {
                    required property var modelData
                    width: parent.width / 3
                    spacing: 3
                    Label { text: parent.modelData[0]; font.pixelSize: Theme.small; color: Theme.text2 }
                    Label { width: parent.width - 16; text: parent.modelData[1] || "–"; font.weight: Font.Medium }
                }
            }
        }
    }

    Label {
        topPadding: 12
        visible: Driver.notes.length
        text: "What is new"
        font { pixelSize: 17; weight: Font.DemiBold }
    }
    Repeater {
        model: Driver.notes
        Card {
            id: release
            required property var modelData
            required property int index
            property bool open: index === 0
            width: parent.width
            padding: 18
            Item {
                width: parent.width
                height: 24
                Label { text: release.modelData.version; font { pixelSize: 15; weight: Font.DemiBold } }
                Label {
                    anchors.right: parent.right
                    text: new Date(release.modelData.date).toLocaleDateString(Qt.locale(), Locale.LongFormat)
                    font.pixelSize: Theme.small
                    color: Theme.text2
                }
                TapHandler { onTapped: release.open = !release.open }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }
            Column {
                visible: release.open
                width: parent.width
                topPadding: 10
                spacing: 9
                Repeater {
                    model: release.modelData.items
                    Row {
                        required property string modelData
                        spacing: 10
                        Rectangle { y: 8; width: 5; height: 5; radius: 2.5; color: Theme.text3 }
                        Label { width: release.width - 36 - 15; text: parent.modelData; lineHeight: 1.2
                                wrapMode: Text.Wrap }
                    }
                }
            }
        }
    }
}
