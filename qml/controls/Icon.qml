import QtQuick

// An icon of the app in any color
Image {
    property string name
    property color color: Theme.text2
    property int size: 20

    width: size
    height: size
    sourceSize: Qt.size(size * 2, size * 2)
    source: name ? "image://icon/" + name + "/" + color.toString().slice(1) : ""
}
