import QtQuick
import QtQuick.Controls

CheckBox {
    id: control
    property string detail: ""
    implicitHeight: Math.max(Theme.controlHeight, contentItem.implicitHeight + topPadding + bottomPadding)
    implicitWidth: Math.max(labelText.implicitWidth, detailText.implicitWidth) + indicator.width + spacing + leftPadding + rightPadding
    spacing: 10
    padding: 10
    font.family: Theme.body
    font.pixelSize: detail.length ? Theme.keySize : Theme.bodySize
    font.weight: detail.length ? Font.DemiBold : Font.Normal
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    indicator: Rectangle {
        x: control.leftPadding
        y: control.topPadding + Math.max(0, Math.round((control.font.pixelSize * 1.25 - height) / 2))
        width: 18; height: 18
        radius: 4
        color: control.checked ? (control.enabled ? Theme.accent : Theme.secondary)
             : control.down ? Theme.pressed : Theme.paper
        border.color: control.checked ? color : control.enabled ? Theme.controlBorder : Theme.border
        Canvas {
            id: checkMark
            anchors.fill: parent
            visible: control.checked
            onVisibleChanged: if (visible) requestPaint()
            onPaint: {
                const ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                ctx.strokeStyle = Theme.paper; ctx.lineWidth = 1.6;
                ctx.lineCap = "round"; ctx.lineJoin = "round";
                ctx.beginPath(); ctx.moveTo(4, 9); ctx.lineTo(7.5, 12.5); ctx.lineTo(14, 6); ctx.stroke();
            }
        }
    }
    contentItem: Item {
        implicitHeight: labels.implicitHeight
        Column {
            id: labels
            x: control.indicator.width + control.spacing
            width: Math.max(0, parent.width - x)
            spacing: Theme.textGap
            Text {
                id: labelText
                width: parent.width
                text: control.text
                textFormat: Text.PlainText
                font: control.font
                color: control.enabled ? Theme.ink : Theme.secondary
                wrapMode: Text.WordWrap
                lineHeightMode: Text.FixedHeight; lineHeight: 22
            }
            Text {
                id: detailText
                width: parent.width
                visible: text.length > 0
                text: control.detail
                textFormat: Text.PlainText
                font.family: Theme.body; font.weight: Font.Normal
                font.pixelSize: Theme.labelSize
                color: Theme.secondary
                wrapMode: Text.WordWrap
                lineHeightMode: Text.FixedHeight; lineHeight: 20
            }
        }
    }
    background: ControlBackground { targetControl: control }
    Accessible.description: detail
}
