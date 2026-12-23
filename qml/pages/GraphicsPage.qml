import QtQuick
import QtQuick.Dialogs
import QtQuick.Templates as T
import Nvapp
import Nvapp.Backend

Item {
    id: page
    property string profile: "global"
    readonly property bool global: profile === "global"
    readonly property var entries: {
        const added = Profiles.programs.map(p => ({ id: p.id, name: p.name, cover: "", hero: "" }))
        return Games.library.concat(added)
    }
    readonly property var entry: entries.find(e => e.id === profile)
    readonly property int changes: { Profiles.revision; return Profiles.ownCount(profile) }
    readonly property string latency: { Profiles.revision; return Profiles.value(profile, "lowLatency") }
    readonly property var launch: { Profiles.revision; return Profiles.launchSettings(profile) }

    FileDialog {
        id: dialog
        title: "Choose the program file of a game"
        onAccepted: {
            const id = Profiles.addProgram(selectedFile)
            if (id) page.profile = id
        }
    }

    // All games, and each game
    Rectangle {
        id: list
        width: 268
        height: parent.height
        color: "transparent"
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.line }

        component Row1: T.AbstractButton {
            id: item
            property string profileId
            property string label
            property url picture
            property string iconName
            readonly property bool current: page.profile === profileId
            readonly property int changes: { Profiles.revision; return Profiles.ownCount(profileId) }
            height: 48
            hoverEnabled: true
            Accessible.name: label
            onClicked: page.profile = profileId
            background: Rectangle {
                radius: 9
                color: item.current ? Theme.accentSoft : item.hovered ? Theme.raised : "transparent"
                FocusRing { target: item }
            }
            contentItem: Item {
                Picture {
                    id: cover
                    visible: !item.iconName
                    x: 8; y: 6; width: 24; height: 36; radius: 4
                    source: item.picture
                    name: item.label
                }
                Icon {
                    visible: item.iconName
                    x: 9; anchors.verticalCenter: parent.verticalCenter
                    name: item.iconName
                    size: 22
                    color: item.current ? Theme.accentText : Theme.text2
                }
                Label {
                    anchors { left: parent.left; leftMargin: 44; right: count.left; rightMargin: 6
                              verticalCenter: parent.verticalCenter }
                    text: item.label
                    elide: Text.ElideRight
                    wrapMode: Text.NoWrap
                    font.weight: item.current ? Font.DemiBold : Font.Normal
                }
                Label {
                    id: count
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    text: item.profileId !== "global" && item.changes ? item.changes : ""
                    font { pixelSize: 12; weight: Font.DemiBold }
                    color: Theme.accentText
                }
            }
        }

        Column {
            id: top
            x: 14; y: 24
            width: parent.width - 28
            spacing: 8
            Row1 { width: parent.width; profileId: "global"; label: "All games"; iconName: "globe" }
            SearchField { id: search; width: parent.width; placeholderText: "Search games" }
        }
        ListView {
            id: view
            anchors { top: top.bottom; topMargin: 8; bottom: add.top; bottomMargin: 10
                      left: parent.left; leftMargin: 14; right: parent.right; rightMargin: 14 }
            clip: true
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            model: page.entries.filter(e => e.name.toLowerCase().includes(search.text.toLowerCase()))
            delegate: Row1 {
                required property var modelData
                width: view.width
                profileId: modelData.id
                label: modelData.name
                picture: modelData.cover
            }
            Label {
                visible: view.count === 0
                width: parent.width
                padding: 10
                text: search.text ? "No game has this name." : "No games yet."
                color: Theme.text2
                font.pixelSize: Theme.small
            }
        }
        Action {
            id: add
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 14 }
            iconName: "plus"
            text: "Add a program"
            onClicked: dialog.open()
        }
    }

    Page {
        id: content
        anchors { left: list.right; right: parent.right; top: parent.top; bottom: parent.bottom }
        maximumWidth: 900

        // Every profile starts at the top
        Connections { target: page; function onProfileChanged() { content.contentY = 0 } }

        Item {
            width: parent.width
            height: page.global || !page.entry?.hero ? heading.implicitHeight : 168

            RoundedImage {
                anchors.fill: parent
                visible: !page.global && !empty
                source: page.global ? "" : page.entry?.hero ?? ""
                radius: Theme.radius
                shade: 0.78
            }
            Item {
                id: heading
                readonly property bool onPicture: parent.height === 168
                readonly property int inset: onPicture ? 20 : 0
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: inset }
                implicitHeight: 62
                height: 62
                Column {
                    anchors { left: parent.left; right: buttons.left; rightMargin: 20; bottom: parent.bottom }
                    spacing: 4
                    Label {
                        width: parent.width
                        text: page.global ? "All games" : page.entry?.name ?? page.profile.slice(4)
                        elide: Text.ElideRight
                        wrapMode: Text.NoWrap
                        color: heading.onPicture ? "#ffffff" : Theme.text
                        font { pixelSize: Theme.title; weight: Font.DemiBold; letterSpacing: -0.4 }
                    }
                    Label {
                        width: parent.width
                        text: page.global ? "These settings apply to every game that has none of its own."
                            : page.changes ? "What you change here only applies to this game."
                                           : "Uses the settings for all games. Change one to make it differ here."
                        color: heading.onPicture ? "#d5dbd7" : Theme.text2
                    }
                }
                Row {
                    id: buttons
                    anchors { right: parent.right; bottom: parent.bottom }
                    spacing: 8
                    Action {
                        visible: page.changes > 0
                        iconName: "reset"
                        text: "Reset"
                        onClicked: Profiles.resetAll(page.profile)
                    }
                    Action {
                        visible: page.profile.startsWith("exe:") && !Games.library.some(g => g.id === page.profile)
                        iconName: "trash"
                        Accessible.name: "Remove this program"
                        onClicked: {
                            const id = page.profile
                            page.profile = "global"
                            Profiles.removeProgram(id)
                        }
                    }
                }
            }
        }

        Notice {
            width: parent.width
            visible: !Profiles.enabled
            title: "Game settings are off"
            text: "You can choose settings now. Games only follow them once this is turned on."
            action: "Turn on"
            onTriggered: Profiles.enabled = true
        }

        Notice {
            width: parent.width
            visible: page.launch.length > 0 && !Games.usesRunCommand(page.profile)
            warning: true
            readonly property bool program: page.profile.startsWith("exe:")
            readonly property string command: program ? Profiles.runCommand.replace(" %command%", "") : Profiles.runCommand
            title: page.global ? "One more step for some games" : "One more step for this game"
            text: page.launch.join(", ") + (page.launch.length > 1 ? " need " : " needs ")
                  + (program ? "this command in front of the program:"
                     : page.global ? "a launch option in every Vulkan or Windows game. In Steam, open the properties of the "
                                     + "game and enter this under launch options:"
                     : "a launch option. In Steam, open the properties of the game and enter this under launch options:")
                  + "\n" + command
            action: copied.running ? "Copied" : "Copy"
            onTriggered: { clipboard.text = command; clipboard.selectAll(); clipboard.copy(); copied.restart() }
            Timer { id: copied; interval: 1800 }
            TextEdit { id: clipboard; visible: false }
        }

        Repeater {
            model: Profiles.groups
            Column {
                id: group
                required property var modelData
                required property int index
                readonly property var settings: modelData.settings.filter(s => page.global || !s.globalOnly)
                width: parent.width
                spacing: 10
                topPadding: index ? 10 : 0
                Label { text: group.modelData.title; font { pixelSize: 17; weight: Font.DemiBold } }
                Card {
                    width: parent.width
                    padding: 0
                    Item {
                        visible: group.index === 0
                        width: parent.width
                        height: visible ? 124 : 0
                        FramePipeline {
                            x: 20; y: 24
                            width: parent.width - 40
                            mode: page.latency
                        }
                        Rectangle { anchors.bottom: parent.bottom; x: 20; width: parent.width - 40; height: 1
                                    color: Theme.line }
                    }
                    Repeater {
                        model: group.settings
                        SettingRow {
                            required property var modelData
                            required property int index
                            x: 20
                            width: group.width - 40
                            setting: modelData
                            profile: page.profile
                            last: index === group.settings.length - 1
                        }
                    }
                }
            }
        }
        Label {
            width: parent.width
            text: "Most changes take effect when a game starts. The frame limit and the low latency modes Off and On "
                  + "also reach running games."
            font.pixelSize: Theme.small
            color: Theme.text2
        }
    }
}
