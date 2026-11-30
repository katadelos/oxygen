import QtQuick
import QtQuick.Controls

CheckBox {
    id: control
    property string detail: ""
    implicitHeight: Math.max(Theme.controlHeight, contentItem.implicitHeight + topPadding + bottomPadding)
    implicitWidth: Math.max(labelText.implicitWidth, detailText.implicitWidth) + indicator.width + spacing + leftPadding + rightPadding
    spacing: 12
    topPadding: 8
    bottomPadding: 8
    leftPadding: 12
    rightPadding: 12
    font.family: Theme.body; font.styleName: "Regular"
    font.pixelSize: Theme.bodySize
    font.weight: Font.Normal
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    indicator: Rectangle {
        x: control.leftPadding
        y: control.topPadding + Math.max(0, (control.font.pixelSize * 1.4 - height) / 2)
        width: 20; height: 20
        radius: 2
        color: control.checked ? (control.enabled ? Theme.ink : Theme.secondary)
             : control.down ? Theme.pressed : Theme.paper
        border.color: control.enabled ? Theme.ink : Theme.secondary
        Canvas {
            id: checkMark
            anchors.fill: parent
            visible: control.checked
            onVisibleChanged: if (visible) requestPaint()
            onPaint: {
                const ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                ctx.strokeStyle = "white"; ctx.lineWidth = 1.8;
                ctx.lineCap = "round"; ctx.lineJoin = "round";
                ctx.beginPath(); ctx.moveTo(5, 10); ctx.lineTo(9, 14); ctx.lineTo(16, 6); ctx.stroke();
            }
        }
    }
    contentItem: Item {
        implicitHeight: labels.implicitHeight
        Column {
            id: labels
            x: control.indicator.width + control.spacing
            width: Math.max(0, parent.width - x)
            spacing: 4
            Text {
                id: labelText
                width: parent.width
                text: control.text
                font: control.font
                color: control.enabled ? Theme.ink : Theme.secondary
                wrapMode: Text.WordWrap
                lineHeight: 1.4
            }
            Text {
                id: detailText
                width: parent.width
                visible: text.length > 0
                text: control.detail
                font.family: Theme.body; font.styleName: "Regular"
                font.pixelSize: Theme.captionSize
                color: Theme.secondary
                wrapMode: Text.WordWrap
                lineHeight: 1.4
            }
        }
    }
    background: ControlBackground { targetControl: control }
    Accessible.description: detail
}
