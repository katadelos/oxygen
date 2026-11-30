import QtQuick

Rectangle {
    id: surface
    required property var targetControl
    property color baseColor: "transparent"
    property color hoverColor: Theme.control
    property color pressedColor: Theme.pressed
    property bool focusVisible: targetControl.visualFocus
    radius: Theme.radius
    color: !targetControl.enabled ? baseColor
        : targetControl.down ? pressedColor
        : targetControl.hovered ? hoverColor : baseColor
    border.width: 0
    border.color: targetControl.enabled ? Theme.controlBorder : Theme.border
    Rectangle {
        anchors.fill: parent; anchors.margins: -3
        radius: surface.radius + 3
        color: "transparent"
        border.width: 2; border.color: Theme.accent
        visible: surface.targetControl.enabled && surface.focusVisible
    }
}
