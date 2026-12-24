import QtQuick
import Nvapp.Backend

Page {
    id: page
    maximumWidth: 900
    signal themePicked(string choice)

    Label { text: "Settings"; font { pixelSize: Theme.title; weight: Font.DemiBold; letterSpacing: -0.4 } }

    Notice {
        width: parent.width
        visible: Profiles.error
        warning: true
        title: "Something went wrong"
        text: Profiles.error
    }

    component Entry: Item {
        id: entry
        property string title
        property string text
        property bool last: false
        default property alias control: holder.data
        x: 20
        width: parent.width - 40
        height: Math.max(words.implicitHeight, 44) + 32
        Column {
            id: words
            anchors { left: parent.left; right: holder.left; rightMargin: 28; verticalCenter: parent.verticalCenter }
            spacing: 3
            Label { width: parent.width; text: entry.title; font.weight: Font.DemiBold }
            Label { width: parent.width; text: entry.text; font.pixelSize: Theme.small; color: Theme.text2
                    lineHeight: 1.15 }
        }
        Row { id: holder; anchors { right: parent.right; verticalCenter: parent.verticalCenter } }
        Rectangle { visible: !entry.last; anchors.bottom: parent.bottom; width: parent.width; height: 1
                    color: Theme.line }
    }

    Card {
        width: parent.width
        padding: 0
        Entry {
            title: "Game settings"
            text: "Games follow the settings under Graphics. Turning this off removes everything nvapp has added for "
                  + "games, your choices are kept."
            Toggle {
                checked: Profiles.enabled
                Accessible.name: "Game settings"
                onToggled: { Profiles.enabled = checked; checked = Qt.binding(() => Profiles.enabled) }
            }
        }
        Entry {
            title: "Appearance"
            text: "Follow the desktop, or always dark or light."
            Segments {
                options: [{ value: "system", label: "Desktop" }, { value: "dark", label: "Dark" },
                          { value: "light", label: "Light" }]
                value: Theme.choice
                onPicked: v => page.themePicked(v)
            }
        }
        Entry {
            visible: Gpu.cards.length > 1
            height: visible ? 76 : 0
            title: "Graphics card"
            text: "The card that Home and Performance show."
            Dropdown {
                width: 280
                options: Gpu.cards.map((name, i) => ({ value: i, label: name }))
                value: Gpu.current
                onPicked: v => Gpu.current = v
            }
        }
        Entry {
            title: "Saved tuning"
            text: "Stops applying power limit, clocks and fan speed at every start."
            last: true
            Action { text: "Forget"; enabled: !Gpu.applying; onClicked: Gpu.forget() }
        }
    }

    Label { topPadding: 12; text: "What nvapp adds to your account"
            font { pixelSize: 17; weight: Font.DemiBold } }
    Card {
        width: parent.width
        Column {
            width: parent.width
            spacing: 14
            Repeater {
                model: [
                    ["~/.local/share/vulkan/implicit_layer.d/nvapp.*.json",
                     "Loads the layer into Vulkan and DirectX games. The variable DISABLE_NVAPP=1 turns it off for one start."],
                    ["~/.nv/nvidia-application-profiles-rc.d/60-nvapp", "Settings for native OpenGL games, read by the driver."],
                    ["~/.config/environment.d/60-nvapp.conf", "Low latency, DLSS and shader cache settings for all games. Read when you log in."],
                    ["~/.config/nvapp", "Your choices."],
                ]
                Column {
                    required property var modelData
                    width: parent.width
                    spacing: 2
                    Label { width: parent.width; text: parent.modelData[0]; font { family: "monospace"; pixelSize: Theme.small }
                            wrapMode: Text.WrapAnywhere }
                    Label { width: parent.width; text: parent.modelData[1]; font.pixelSize: Theme.small; color: Theme.text2 }
                }
            }
        }
    }
    Label {
        width: parent.width
        text: "nvapp " + Qt.application.version + ". Only tested on a GeForce RTX 3090 so far. An independent project, not made, supported "
              + "or approved by NVIDIA."
        font.pixelSize: Theme.small
        color: Theme.text2
    }
}
