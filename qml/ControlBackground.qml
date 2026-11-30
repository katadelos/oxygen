import QtQuick

Rectangle {
    required property var targetControl
    property color baseColor: "transparent"
    property color hoverColor: Theme.control
    property color pressedColor: Theme.pressed
    radius: Theme.radius
    color: !targetControl.enabled ? baseColor
        : targetControl.down ? pressedColor
        : targetControl.hovered ? hoverColor : baseColor
    border.width: targetControl.enabled && targetControl.visualFocus ? 2 : 0
    border.color: Theme.ink
}
