import QtQuick
import Nvapp.Backend

Page {
    id: page

    // After a change of the picture: the old values come back if nobody confirms
    property var undo: null // { display, changes }
    property int secondsLeft: 0

    function apply(display, changes, old, risky) {
        Displays.apply(display.name, changes)
        if (risky) {
            undo = { display: display.name, changes: old }
            secondsLeft = 15
            countdown.restart()
        }
    }
    function revert() {
        countdown.stop()
        Displays.apply(undo.display, undo.changes)
        undo = null
    }

    Timer {
        id: countdown
        interval: 1000
        repeat: true
        onTriggered: if (--page.secondsLeft <= 0) page.revert()
    }

    Label { text: "Display"; font { pixelSize: Theme.title; weight: Font.DemiBold; letterSpacing: -0.4 } }

    Rectangle {
        width: parent.width
        height: 72
        visible: page.undo !== null
        radius: Theme.radius
        color: Theme.accentSoft
        Label {
            anchors { left: parent.left; leftMargin: 18; right: answer.left; rightMargin: 18
                      verticalCenter: parent.verticalCenter }
            text: "Keep this picture? It goes back in " + page.secondsLeft + " seconds."
            font.weight: Font.DemiBold
        }
        Row {
            id: answer
            anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter }
            spacing: 8
            Action { text: "Go back"; onClicked: page.revert() }
            Action { text: "Keep"; primary: true; onClicked: { countdown.stop(); page.undo = null } }
        }
    }

    Notice {
        width: parent.width
        visible: !Displays.supported
        warning: true
        title: "Not available on this desktop"
        text: "Display settings need KDE Plasma. On other desktops, use their own display settings."
    }
    Notice {
        width: parent.width
        visible: Displays.supported && Displays.error
        warning: true
        title: "No displays found"
        text: Displays.error
        action: "Try again"
        onTriggered: Displays.refresh()
    }

    Repeater {
        model: Displays.displays
        Card {
            id: card
            required property var modelData
            readonly property var display: modelData
            readonly property var size: display.resolutions.find(r => r.value === display.resolution)
            width: parent.width
            padding: 0

            component Entry: Item {
                id: entry
                property string title
                property string text
                property bool last: false
                default property alias control: holder.data
                x: 20
                width: card.width - 40
                height: Math.max(words.implicitHeight, 44) + 28
                Column {
                    id: words
                    anchors { left: parent.left; right: holder.left; rightMargin: 28; verticalCenter: parent.verticalCenter }
                    spacing: 3
                    Label { width: parent.width; text: entry.title; font.weight: Font.DemiBold }
                    Label { width: parent.width; visible: text; text: entry.text; font.pixelSize: Theme.small
                            color: Theme.text2; lineHeight: 1.15 }
                }
                Row {
                    id: holder
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                }
                Rectangle { visible: !entry.last; anchors.bottom: parent.bottom; width: parent.width; height: 1
                            color: Theme.line }
            }

            Item {
                x: 20
                width: card.width - 40
                height: 84
                Rectangle {
                    id: badge
                    anchors.verticalCenter: parent.verticalCenter
                    width: 46; height: 46; radius: 12
                    color: Theme.raised
                    Icon { anchors.centerIn: parent; name: "display"; size: 24; color: Theme.text }
                }
                Column {
                    anchors { left: badge.right; leftMargin: 14; verticalCenter: parent.verticalCenter }
                    spacing: 3
                    Label { text: card.display.name + (card.display.inches ? ", " + card.display.inches + " inch" : "")
                            font { pixelSize: 17; weight: Font.DemiBold } }
                    Label { text: card.display.resolution + " at " + card.display.rate.toFixed(0) + " Hz"
                            font.pixelSize: Theme.small; color: Theme.text2 }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
            }

            Entry {
                title: "Resolution"
                Dropdown {
                    options: card.display.resolutions
                    value: card.display.resolution
                    onPicked: v => {
                        const rates = card.display.resolutions.find(r => r.value === v).rates
                        // Stay as close to the current refresh rate as possible
                        const best = rates.reduce((a, b) => Math.abs(b.rate - card.display.rate)
                                                            < Math.abs(a.rate - card.display.rate) ? b : a)
                        page.apply(card.display, { mode: best.value }, { mode: card.display.mode }, true)
                    }
                }
            }
            Entry {
                title: "Refresh rate"
                Dropdown {
                    options: card.size ? card.size.rates : []
                    value: card.display.mode
                    onPicked: v => page.apply(card.display, { mode: v }, { mode: card.display.mode }, true)
                }
            }
            Entry {
                visible: card.display.vrr
                height: visible ? implicitHeight || 86 : 0
                title: "G-SYNC and variable refresh rate"
                text: "The display follows the frame rate of the game. No tearing and less delay below the maximum "
                      + "refresh rate."
                Segments {
                    options: [{ value: "never", label: "Off" }, { value: "automatic", label: "Fullscreen" },
                              { value: "always", label: "Always" }]
                    value: card.display.vrr
                    onPicked: v => page.apply(card.display, { vrr: v }, { vrr: card.display.vrr }, false)
                }
            }
            Entry {
                visible: card.display.hdrSupported
                height: visible ? 76 : 0
                title: "HDR"
                text: "More brightness and color in games and films that support it."
                Toggle {
                    checked: card.display.hdr
                    Accessible.name: "HDR"
                    onToggled: page.apply(card.display, { hdr: checked }, { hdr: !checked }, true)
                }
            }
            Entry {
                visible: card.display.vibrance !== undefined
                height: visible ? implicitHeight || 86 : 0
                title: "Digital vibrance"
                text: "Stronger or paler colors on the whole display, not only in games. Set again at every login."
                last: card.display.brightness < 0
                ValueSlider {
                    from: -Displays.vibranceLimit; to: Displays.vibranceLimit
                    unit: "%"
                    signed: true
                    value: card.display.vibrance ?? 0
                    Accessible.name: "Digital vibrance"
                    onPicked: v => Displays.setVibrance(card.display.name, v)
                }
            }
            Entry {
                visible: card.display.brightness >= 0
                height: visible ? 72 : 0
                title: "Brightness"
                last: true
                ValueSlider {
                    from: 5; to: 100
                    unit: "%"
                    value: Math.round(card.display.brightness * 100)
                    onPicked: v => page.apply(card.display, { brightness: v / 100 }, {}, false)
                }
            }
        }
    }
}
