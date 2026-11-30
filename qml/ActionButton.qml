import QtQuick
import QtQuick.Controls

Button {
    id: control
    property bool primary: false
    property bool quiet: false
    implicitHeight: Theme.controlHeight
    implicitWidth: Math.max(quiet ? Theme.controlHeight : 100,
                           textItem.implicitWidth + leftPadding + rightPadding)
    horizontalPadding: quiet ? 12 : 18
    font.family: Theme.body
    font.styleName: primary ? "Medium" : "Regular"
    font.pixelSize: Theme.bodySize
    font.weight: primary ? Font.Medium : Font.Normal
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    background: ControlBackground {
        targetControl: control
        baseColor: control.primary ? control.enabled ? Theme.ink : Theme.control : "transparent"
        hoverColor: control.primary ? "#444444" : Theme.control
        pressedColor: control.primary ? "#111111" : Theme.pressed
        border.width: 0
        Rectangle {
            anchors.fill: parent; anchors.margins: -4
            radius: Theme.radius
            color: "transparent"
            border.width: 2; border.color: Theme.ink
            visible: control.enabled && control.visualFocus
        }
    }
    contentItem: Text {
        id: textItem
        text: control.text
        font: control.font
        color: !control.enabled ? Theme.secondary : control.primary ? Theme.paper : Theme.ink
        elide: Text.ElideRight
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    Accessible.name: control.text
}
