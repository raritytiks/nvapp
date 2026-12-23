pragma Singleton
import QtQuick

QtObject {
    // "system", "dark" or "light"
    property string choice: "system"
    readonly property bool dark: choice === "system"
                                 ? Application.styleHints.colorScheme !== Qt.ColorScheme.Light
                                 : choice === "dark"

    readonly property color window: dark ? "#0f1211" : "#f3f5f2"
    readonly property color sidebar: dark ? "#0b0e0d" : "#e9ece8"
    readonly property color card: dark ? "#171b1a" : "#ffffff"
    readonly property color raised: dark ? "#222826" : "#eef1ed"
    readonly property color hover: dark ? "#1d2321" : "#f5f7f4"
    readonly property color pressed: dark ? "#2a312f" : "#e3e8e1"
    readonly property color line: dark ? "#262c2a" : "#dfe4dd"
    readonly property color popup: dark ? "#1e2422" : "#ffffff"

    readonly property color text: dark ? "#edf1ee" : "#151917"
    readonly property color text2: dark ? "#a3ada8" : "#55605a"
    readonly property color text3: dark ? "#7f8a85" : "#6d7872"

    readonly property color table: dark ? "#191919" : "#ffffff"
    readonly property color tableHover: dark ? "#232323" : "#edf1ea"
    readonly property color tableLine: dark ? "#252525" : "#e2e4e0"
    readonly property color tableValue: dark ? "#cecece" : "#444844"

    // Accent for fills with text on it, for text and icons, and for lines in charts
    readonly property color accent: dark ? "#8fd13c" : "#3f7d0c"
    readonly property color accentHover: dark ? "#a2de55" : "#4b8f13"
    readonly property color accentInk: dark ? "#0f1a03" : "#ffffff"
    readonly property color accentText: dark ? "#a0dc52" : "#37700a"
    readonly property color accentSoft: dark ? "#1f2b16" : "#e4f0d8"
    readonly property color series: dark ? "#6fae1e" : "#4c8f12"

    readonly property color warning: dark ? "#e0a63a" : "#8f5d00"
    readonly property color warningSoft: dark ? "#2b2414" : "#fbf0d9"
    readonly property color critical: dark ? "#ef7d72" : "#b3261e"

    readonly property int radius: 12
    readonly property int small: 13
    readonly property int body: 14
    readonly property int title: 28
}
