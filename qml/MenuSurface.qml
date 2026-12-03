import QtQuick

Item {
    Rectangle {
        x: -2; y: 1; width: parent.width + 4; height: parent.height + 3
        radius: 12; color: Qt.alpha(Theme.ink, 0.05)
    }
    Rectangle {
        y: 2; width: parent.width; height: parent.height
        radius: 10; color: Qt.alpha(Theme.ink, 0.12)
    }
    Rectangle {
        anchors.fill: parent; radius: 10
        color: Theme.paper; border.color: Theme.border
    }
}
