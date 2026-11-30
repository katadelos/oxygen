import QtQuick
import QtQuick.Controls

ComboBox {
    id: control
    property string placeholderText: ""
    implicitHeight: Theme.controlHeight
    implicitWidth: 240
    leftPadding: 14
    rightPadding: 42
    topPadding: 0
    bottomPadding: 0
    font.family: Theme.body
    font.styleName: "Regular"
    font.weight: Font.Normal
    font.pixelSize: Theme.bodySize
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true

    contentItem: Text {
        text: control.displayText.length ? control.displayText : control.placeholderText
        font: control.font
        color: control.enabled ? Theme.ink : Theme.secondary
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    indicator: Canvas {
        x: control.width - width - 14
        y: (control.height - height) / 2
        width: 16; height: 16
        property color strokeColor: control.enabled ? Theme.secondary : Theme.secondary
        onStrokeColorChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
            ctx.strokeStyle = strokeColor; ctx.lineWidth = 1.5;
            ctx.lineCap = "round"; ctx.lineJoin = "round";
            ctx.beginPath(); ctx.moveTo(4, 6); ctx.lineTo(8, 10); ctx.lineTo(12, 6); ctx.stroke();
        }
    }
    background: ControlBackground {
        targetControl: control
        baseColor: Theme.control
        hoverColor: Theme.pressed
    }
    delegate: ItemDelegate {
        id: option
        required property int index
        width: control.popup.width - control.popup.leftPadding - control.popup.rightPadding
        implicitHeight: Math.max(Theme.controlHeight, optionText.implicitHeight + 16)
        leftPadding: 12; rightPadding: 12
        topPadding: 8; bottomPadding: 8
        text: control.textAt(index)
        font: control.font
        highlighted: control.highlightedIndex === index
        hoverEnabled: true
        contentItem: Text {
            id: optionText
            text: option.text
            font: option.font
            color: Theme.ink
            wrapMode: Text.WordWrap
            verticalAlignment: Text.AlignVCenter
            lineHeight: 1.4
        }
        background: ControlBackground {
            targetControl: option
            hoverColor: Theme.pressed
        }
    }
    popup: Popup {
        y: control.height + 6
        width: control.width
        implicitHeight: Math.min(360, contentItem.implicitHeight + topPadding + bottomPadding)
        padding: 6
        margins: 12
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        }
        background: Rectangle {
            radius: Theme.radius
            color: Theme.control
        }
    }
}
