import QtQuick
import Nvapp.Backend

Page {
    id: page
    signal profileRequested(string id)

    readonly property var status: Gpu.status
    readonly property var limits: ({
        temperature: "Slowed down by its temperature target",
        power: "At its power limit",
        hardware: "Slowed down by the hardware protection",
        idle: status.load > 15 ? "Working below full load" : "Idle",
        none: status.load > 60 ? "Working at full clocks" : "Ready",
    })

    Column {
        width: parent.width
        spacing: 4
        bottomPadding: 6
        Label {
            text: Gpu.available ? Gpu.info.name.replace("NVIDIA ", "") : "No NVIDIA graphics card"
            font { pixelSize: Theme.title; weight: Font.DemiBold; letterSpacing: -0.4 }
        }
        Label {
            text: Gpu.available ? page.limits[page.status.limitedBy] + ". Driver " + Driver.version : Gpu.error
            color: Theme.text2
        }
    }

    Notice {
        width: parent.width
        visible: !Profiles.enabled
        title: "Game settings are off"
        text: "Turn them on to use low latency, frame limits and the other game settings. nvapp then "
              + "adds a small Vulkan layer to your user account. You can turn it off again at any time."
        action: "Turn on"
        onTriggered: Profiles.enabled = true
    }
    Notice {
        width: parent.width
        visible: Profiles.error
        warning: true
        title: "Settings could not be saved"
        text: Profiles.error
    }

    Repeater {
        model: Games.running
        RunningGame {
            required property var modelData
            width: page.contentItem.children[0].width
            game: modelData
            onOpened: page.profileRequested(modelData.id)
        }
    }

    // The five values that say how the card is doing
    Card {
        width: parent.width
        visible: Gpu.available
        padding: 0
        Row {
            id: tiles
            width: parent.width
            readonly property var entries: !Gpu.available ? [] : [
                { name: "Load", value: page.status.load + "%", part: page.status.load / 100,
                  note: page.status.performanceState >= 0 ? "State P" + page.status.performanceState : "" },
                { name: "Temperature", value: page.status.temperature + "°C",
                  part: page.status.temperature / 100,
                  note: page.status.fan >= 0 ? "Fan " + page.status.fan + "%" : "" },
                { name: "Power", value: Math.round(page.status.power) + " W",
                  part: page.status.power / page.status.powerLimit,
                  note: "of " + Math.round(page.status.powerLimit) + " W" },
                { name: "Video memory", value: page.status.memoryUsed.toFixed(1) + " GB",
                  part: page.status.memoryUsed / page.status.memoryTotal,
                  note: "of " + page.status.memoryTotal.toFixed(0) + " GB" },
                { name: "Core clock", value: page.status.coreClock + " MHz",
                  part: page.status.coreClock / Gpu.info.maxCoreClock,
                  note: "Memory " + page.status.memoryClock + " MHz" },
            ]
            Repeater {
                model: Gpu.available ? 5 : 0
                Item {
                    id: tile
                    required property int index
                    readonly property var entry: tiles.entries[index]
                    width: tiles.width / 5
                    height: 132
                    Rectangle { visible: tile.index > 0; y: 20; width: 1; height: parent.height - 40
                                color: Theme.line }
                    Column {
                        anchors { left: parent.left; right: parent.right; margins: 20
                                  verticalCenter: parent.verticalCenter }
                        spacing: 6
                        Label { text: tile.entry.name; font.pixelSize: Theme.small; color: Theme.text2 }
                        Label { text: tile.entry.value; wrapMode: Text.NoWrap
                                font { pixelSize: 23; weight: Font.DemiBold; letterSpacing: -0.3 } }
                        Rectangle {
                            width: parent.width; height: 4; radius: 2
                            color: Theme.accentSoft
                            Rectangle {
                                width: parent.width * Math.max(0, Math.min(tile.entry.part, 1))
                                height: 4; radius: 2
                                color: Theme.series
                                Behavior on width { NumberAnimation { duration: 400; easing.type: Easing.OutCubic } }
                            }
                        }
                        Label { text: tile.entry.note; font.pixelSize: 12; color: Theme.text2
                                wrapMode: Text.NoWrap; elide: Text.ElideRight; width: parent.width }
                    }
                }
            }
        }
    }

    // The two settings that are changed most
    Card {
        width: parent.width
        padding: 0
        Repeater {
            model: ["lowLatency", "fpsLimit"]
            SettingRow {
                required property string modelData
                required property int index
                x: 20
                width: page.contentItem.children[0].width - 40
                setting: Profiles.groups[0].settings.find(s => s.key === modelData)
                profile: "global"
                last: index === 1
            }
        }
    }

    Label {
        topPadding: 12
        visible: Games.library.length
        text: "Your games"
        font { pixelSize: 17; weight: Font.DemiBold }
    }
    Flow {
        width: parent.width
        spacing: 14
        Repeater {
            model: Games.library.slice(0, 12)
            GameCover {
                required property var modelData
                game: modelData
                onOpened: page.profileRequested(modelData.id)
            }
        }
    }
    Label {
        visible: !Games.library.length
        width: parent.width
        text: "No Steam library was found. Add programs under Graphics."
        color: Theme.text2
    }
}
