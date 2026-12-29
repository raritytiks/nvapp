import QtQuick
import QtQuick.Templates as T
import Nvapp
import Nvapp.Backend

Item {
    id: page
    property string profile: "global"
    readonly property bool global: profile === "global"
    readonly property var entries: {
        const added = Profiles.programs.filter(p => !Games.library.some(g => g.id === p.id))
                                       .map(p => ({ id: p.id, name: p.name, cover: "", hero: "" }))
        return Games.library.concat(added)
    }
    readonly property var entry: entries.find(e => e.id === profile)
    readonly property int changes: { Profiles.revision; return Profiles.ownCount(profile) }
    readonly property var steam: { Games.library; return Games.launchOverrides(profile) }
    readonly property var launch: {
        Profiles.revision
        const fixed = Displays.displays.length && Displays.displays.every(d => d.vrr === "never")
        return Profiles.launchSettings(profile).filter(s => !(fixed && s === "Monitor Technology"))
    }

    // All games, and each game
    Rectangle {
        id: list
        width: page.width < 940 ? 205 : 247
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
            Row1 { width: parent.width; profileId: "global"; label: "Global Settings"; iconName: "globe" }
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
            onClicked: {
                const id = Profiles.browseProgram()
                if (id) page.profile = id
            }
        }
    }

    Page {
        id: content
        anchors { left: list.right; right: parent.right; top: parent.top; bottom: parent.bottom }
        maximumWidth: 1280
        spacing: 12
        objectName: "driverTable"

        // Every profile starts at the top
        Connections { target: page; function onProfileChanged() { content.contentY = 0 } }

        Item {
            width: parent.width
            height: Math.max(56, heading.implicitHeight)
            Picture {
                id: cover
                width: 38; height: 56; radius: 4
                anchors.verticalCenter: parent.verticalCenter
                visible: !page.global
                source: page.entry?.cover ?? ""
                name: page.entry?.name ?? ""
            }
            Column {
                id: heading
                anchors { left: parent.left; leftMargin: page.global ? 0 : 52
                          right: buttons.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                spacing: 4
                Label {
                    width: parent.width
                    text: page.global ? "Global Settings" : page.entry?.name ?? page.profile.slice(4)
                    elide: Text.ElideRight
                    wrapMode: Text.NoWrap
                    font { pixelSize: 24; weight: Font.DemiBold; letterSpacing: -0.3 }
                }
                Label {
                    width: parent.width
                    text: page.global ? "Defaults for games and programs"
                          : [page.entry?.launcher, ...(page.steam.length ? page.steam
                             : [page.changes ? "Bold values override global settings." : "Using global settings"])]
                            .filter(Boolean).join("   ·   ")
                    color: Theme.text2
                    font.pixelSize: Theme.small
                }
            }
            Row {
                id: buttons
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: 8
                Action {
                    visible: page.changes > 0
                    iconName: "reset"
                    text: "Reset"
                    Accessible.name: page.global ? "Reset global settings" : "Restore global settings for this game"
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

        Notice {
            width: parent.width
            visible: !Profiles.enabled
            title: "Game settings are off"
            text: "You can choose settings now. Games only follow them once this is turned on."
            action: "Turn on"
            onTriggered: Profiles.enabled = true
        }

        Column {
            width: parent.width
            spacing: 0

            component SettingsList: Column {
                required property var group
                width: parent.width
                Repeater {
                    model: group.settings.filter(s => page.global || !s.globalOnly)
                    DriverRow {
                        required property var modelData
                        width: parent.width
                        setting: modelData
                        profile: page.profile
                    }
                }
            }

            component Disclosure: T.AbstractButton {
                id: toggle
                checkable: true
                hoverEnabled: true
                property string section
                text: (checked ? "Hide " : "Show ") + section
                Accessible.name: text
                width: label.implicitWidth + 46
                height: 34
                anchors.right: parent.right
                background: Rectangle {
                    color: toggle.hovered ? Theme.tableHover : Theme.table
                    border.color: toggle.hovered ? Theme.tableValue : Theme.line
                    radius: 3
                    FocusRing { target: toggle; radius: 4 }
                }
                contentItem: Item {
                    Label {
                        id: label
                        x: 11
                        anchors.verticalCenter: parent.verticalCenter
                        text: toggle.text
                        color: Theme.tableValue
                    }
                    Icon {
                        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        name: "chevron"
                        rotation: toggle.checked ? 180 : 0
                        color: Theme.tableValue
                    }
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }

            SettingsList { group: Profiles.groups[0] }
            SettingsList { group: Profiles.groups[1]; visible: legacy.checked }
            Disclosure { id: legacy; objectName: "legacy"; section: "Legacy Settings" }
        }

        Repeater {
            model: Profiles.groups.slice(2)
            Column {
                required property var modelData
                width: parent.width
                spacing: 0
                Label {
                    text: modelData.title
                    topPadding: 8; bottomPadding: 10
                    font { pixelSize: 16; weight: Font.DemiBold }
                }
                Repeater {
                    model: modelData.settings.filter(s => page.global || !s.globalOnly)
                    DriverRow {
                        required property var modelData
                        width: parent.width
                        setting: modelData
                        profile: page.profile
                    }
                }
            }
        }
        Notice {
            width: parent.width
            visible: page.launch.length > 0 && !Games.usesRunCommand(page.profile)
            warning: true
            readonly property bool program: page.profile.startsWith("exe:")
            readonly property string command: program ? Profiles.runCommand.replace(" %command%", "") : Profiles.runCommand
            // Where the launchers of this game take the command
            readonly property var hints: {
                const places = {
                    "Heroic": "In Heroic, add it as a wrapper command in the settings of the game.",
                    "Faugus Launcher": "In Faugus Launcher, add it to the launch arguments of the game.",
                    "Epic Games Launcher": "Epic starts its games itself: put it before Epic Games Launcher. "
                                           + "The games then follow the global value.",
                    "Xodus Nexus": "In Xodus Nexus, add it to the launch options of the game."
                }
                return (page.entry?.launcher ?? "").split(" / ").map(l => places[l]).filter(Boolean)
            }
            readonly property bool fxaaOnly: page.launch.length === 1 && page.launch[0] === "Antialiasing - FXAA"
            readonly property bool latencyOnly: page.launch.length === 1 && page.launch[0] === "Low Latency Mode"
            title: fxaaOnly ? "FXAA applies to native OpenGL only"
                            : latencyOnly ? "Launch option needed for DirectX games" : "Launch option needed"
            text: (fxaaOnly ? "Vulkan and DXVK games can ignore this. For OpenGL, use nvapp-run."
                            : latencyOnly ? "Vulkan games have Low Latency Mode without it. DirectX games also need nvapp-run."
                            : page.launch.join(", ") + (page.launch.length > 1 ? " need " : " needs ") + "nvapp-run.")
                  + (hints.length ? " " + hints.join(" ") : program ? " Place it before the executable." : " In Steam, wrap %command% and keep your other options.")
                  + "\n" + command
            action: copied.running ? "Copied" : "Copy"
            onTriggered: { clipboard.text = command; clipboard.selectAll(); clipboard.copy(); copied.restart() }
            Timer { id: copied; interval: 1800 }
            TextEdit { id: clipboard; visible: false }
        }

        Label {
            width: parent.width
            text: "Select a setting name for details. Restart the game to use all changes."
            font.pixelSize: Theme.small
            color: Theme.text2
        }
    }
}
