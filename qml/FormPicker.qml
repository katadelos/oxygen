pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

ComboBox {
    id: control
    property string placeholderText: ""
    implicitHeight: Math.max(Theme.controlHeight, fieldText.implicitHeight + topPadding + bottomPadding)
    implicitWidth: Math.max(180, fieldText.implicitWidth + leftPadding + rightPadding)
    leftPadding: 13; rightPadding: 36
    verticalPadding: 7
    font.family: Theme.body
    font.weight: Font.Medium
    font.pixelSize: Theme.labelSize
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true

    contentItem: Text {
        id: fieldText
        text: control.displayText.length ? control.displayText : control.placeholderText
        textFormat: Text.PlainText
        font: control.font
        color: control.enabled ? Theme.ink : Theme.secondary
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    indicator: Canvas {
        x: control.width - width - 12
        y: Math.round((control.height - height) / 2)
        width: 14; height: 14
        rotation: control.popup.visible ? 180 : 0
        onPaint: {
            const ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
            ctx.strokeStyle = Theme.secondary; ctx.lineWidth = 1.5;
            ctx.lineCap = "round"; ctx.lineJoin = "round";
            ctx.beginPath(); ctx.moveTo(3, 5); ctx.lineTo(7, 9); ctx.lineTo(11, 5); ctx.stroke();
        }
    }
    background: ControlBackground {
        targetControl: control
        baseColor: control.enabled ? Theme.paper : Theme.disabled
        hoverColor: Theme.canvas
        border.width: 1
        border.color: !control.enabled ? Theme.border
            : control.popup.visible || control.hovered ? Theme.accent : Theme.controlBorder
    }
    ToolTip.visible: hovered && fieldText.truncated && !popup.visible
    ToolTip.text: fieldText.text
    ToolTip.delay: 500
    delegate: ItemDelegate {
        id: option
        required property int index
        width: control.popup.width - control.popup.leftPadding - control.popup.rightPadding
        implicitHeight: Math.max(34, optionText.implicitHeight + topPadding + bottomPadding)
        leftPadding: 10; rightPadding: 30
        verticalPadding: 7
        text: control.textAt(index)
        highlighted: control.highlightedIndex === index
        hoverEnabled: true
        Accessible.selected: control.currentIndex === index
        indicator: Text {
            anchors.right: parent.right; anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            visible: control.currentIndex === option.index
            text: "✓"; color: Theme.accent
            font.family: Theme.body; font.pixelSize: Theme.labelSize; font.weight: Font.Medium
            Accessible.ignored: true
        }
        contentItem: Text {
            id: optionText
            text: option.text
            textFormat: Text.PlainText
            font.family: control.font.family; font.pixelSize: control.font.pixelSize
            font.weight: option.index === control.currentIndex ? Font.Medium : Font.Normal
            color: Theme.ink
            wrapMode: Text.WordWrap
            lineHeightMode: Text.FixedHeight; lineHeight: 20
            verticalAlignment: Text.AlignVCenter
        }
        background: ControlBackground {
            targetControl: option
            radius: 5
            baseColor: option.highlighted ? Theme.tint : "transparent"
            hoverColor: Theme.tint
        }
    }
    popup: Popup {
        y: control.height + 4
        width: control.width
        implicitHeight: Math.min(360, contentItem.implicitHeight + topPadding + bottomPadding)
        padding: 5; margins: 8
        popupType: Popup.Item
        contentItem: ListView {
            clip: true
            pixelAligned: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
        }
        background: Item {
            Rectangle {
                y: 2; width: parent.width; height: parent.height
                radius: 9; color: Qt.alpha(Theme.ink, 0.09)
            }
            Rectangle {
                anchors.fill: parent; radius: 9
                color: Theme.paper; border.color: Theme.border
            }
        }
    }
}
